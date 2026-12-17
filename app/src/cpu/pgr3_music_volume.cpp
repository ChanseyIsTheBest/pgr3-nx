// pgr3-nx (2026-12-15, the user: "the music volume setting does nothing"): the game's music volume to the port's music player.
//
// What the game does. Its music (the front end's MP3, the radio's WMA) is played as XMP title playlists, and the only volume
// it ever gives XMP is 0.0, once, as it takes the playback controller (sub_82290038: `XMPSetVolume(2, 0.0)`). The Music
// Volume of its audio options goes into its sound engine instead (the engine's variable "MusicVolume"; pause, fades and
// ducking are mixed in there and come out as "MusicVolumeOut"), and the engine's update (sub_823A05C0, under its lock, on
// the sound thread) hands the result to
//   sub_82293598(f1 = the volume, r4 = a "set it even if unchanged" flag)
// which keeps it at 0x82796F70 (times 1 - the word at 0x82796FC0 unless the byte at 0x82796F57 is set), and when it changed
// sets it, times the float at 0x82796F68, on the music's voice (the object at 0x82796860, through sub_82413DD8), with the
// line "setting music volume to %.2f". With the byte at 0x82796F5B set it sets 0.0 there instead.
// On the console that voice is what plays the title playlist. Here the playlist is played by the host's decoder
// (rex/audio/wma_player.cpp) at xmp_volume_override (1.0 for this game, as XMPSetVolume's 0.0 would mute it), so the voice's
// volume reached nothing and the menu's Music Volume did nothing.
//
// The hook: the game's function runs as it stood, then the volume it means for the voice (the same product, or 0 with the
// mute byte), times pgr3_music_volume_gain, becomes the host player's scale. Nothing of the game's state is touched.
#include <rex/audio/wma_player.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>
#include <rex/system/xmemory.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

REXCVAR_DEFINE_BOOL(pgr3_music_volume, true, "PGR3",
                    "The game's Music Volume setting (and its pause and fade volumes) applied to the music the port plays. "
                    "false: the music at one volume whatever the game says, as before 2026-12-15");
// The user (2026-12-15), on hearing the game's own level: "the games original balance is a bit quiet could you return the original
// since the volume slider works now". The game's loudest music is 0.25 of the decoder's full scale (Music Volume 10: (10 / 20)
// squared), and until that day this port played the music at 1.0 whatever the setting. 4 puts the setting's 10 back at 1.0 and
// leaves the slider, the pause and the fades their shape below it; 1 is the game's own balance. The result is held at 1.0.
REXCVAR_DEFINE_DOUBLE(pgr3_music_volume_gain, 4.0, "PGR3",
                      "pgr3_music_volume: the factor on the game's music volume. 4 (the default): Music Volume 10 plays at the "
                      "decoder's full scale, as this port played all music before; 1: the game's own level, a quarter of that");

REX_EXTERN(__imp__sub_82293598);  // the game's music volume setter

namespace {

float GuestFloat(uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, rex::memory::GuestPtr(base, address), 4);
  v = __builtin_bswap32(v);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

}  // namespace

REX_HOOK_RAW(sub_82293598) {
  __imp__sub_82293598(ctx, base);
  static const bool on = REXCVAR_GET(pgr3_music_volume);
  if (!on) return;
  const bool muted = *rex::memory::GuestPtr(base, 0x82796F5Bu) != 0;
  float volume = muted ? 0.0f : GuestFloat(base, 0x82796F68u) * GuestFloat(base, 0x82796F70u);
  if (!(volume >= 0.0f)) volume = 0.0f;  // (and not a number)
  static const double gain_key = REXCVAR_GET(pgr3_music_volume_gain);
  static const float gain = gain_key >= 0.0 && gain_key <= 16.0 ? float(gain_key) : 4.0f;
  float played = volume * gain;
  if (played > 1.0f) played = 1.0f;  // the decoder's full scale: the player has no headroom to give
  rex::audio::WmaPlayer::SetTitleScale(played);
  // The log: the first value, and each change of more than a twentieth (a fade is some thirty calls).
  static std::atomic<float> logged{-1.0f};
  const float last = logged.load(std::memory_order_relaxed);
  if (last < 0.0f || std::fabs(volume - last) >= 0.05f) {
    logged.store(volume, std::memory_order_relaxed);
    REXLOG_INFO("[pgr3] the game's music volume: {:.2f}{}, played at {:.2f}", volume, muted ? " (muted by the game)" : "", played);
  }
}
