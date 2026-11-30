# Project Gotham Racing 3: the game's files by kind, and what smaller files would take

Measured 2026-12-01 on the PAL disc with title update 5 (the extracted folder, 6.0 GB, 887 entries), by extension and
first four bytes. The method is docs/media-compression.md's (the base's guide, read in full before any of this): every
re-encode a stand-in `NAME.x` of the same size, the game's own player and mixer unchanged; a re-encode changes the
picture or the sound, so each is an option for the user, ticked by default in the installer.

| Kind | Files | Size | What it is | What the guide's path would do |
|---|---|---|---|---|
| `.stream2` (`00080005`) | 18 | 3,924 MB | the cities' streamed geometry and textures (`Game\Areas\*_sunny.stream2`, read in 19 MB pieces) | LZ4 / ZXC packing (section 4) where it compresses; not measured yet |
| `.wma` (ASF, WMA v2, 44.1 kHz stereo, 160 kbit/s) | 202 | 1,064 MB | the radio (title playlists through XMP) | Opus at about 96-128 kbit/s: -20 to -40 % (it plays now: below) |
| `.bik` (Bink 1, `BIKi`) | 43 | 639 MB | the intro (`intro.bik` / `intro_25.bik`, 181 MB each), the menus' video walls, the loading movies | H.265 at about a third (blur-nx's and kameo-nx's Bink path, section 5): about -420 MB |
| `.pak` (`ENSW`) | 32 | 315 MB | packed game data | LZ4 / ZXC, not measured |
| `.pak_hrd` (`IDNE`) | 80 | 141 MB | packed data (cars' HDR?) | LZ4 / ZXC, not measured |
| `.xwb` (XACT wave banks, versions 22 / 23) | 119 | 140 MB | the sound effects, Geometry Wars' music | `.xmop` (XMA to Opus, section 6), once their codec is listed |
| `.mp3` (256 kbit/s, 44.1 kHz stereo) | 7 | 59 MB | the front end's music, the showroom, the post-race | Opus: about -60 %; small |
| the rest (`.pk2`, `.gm3`, `.dat`, `.xpr`, `.dds`, `.jpg`, `.ini`, `.tga`) | | 77 MB | | left plain (small) |

## The music (2026-12-01): playing

The radio is 202 WMA files and the front end's music 7 MP3 files, all played as title playlists through XMP
(`XMPCreateTitlePlaylist`, `XMPPlayTitlePlaylist`). The SDK answered success and played nothing. Now:

- Hexic 2's host WMA v2 player (hexic2-nx-ult 7fdd485e, the user's own: an ASF demuxer, the SDK's FFmpeg, a resampler
  to 48 kHz, a ring the audio worker takes; `xmp_title_playback`), applied unchanged.
- MP3 in the same player (`WmaPlayer::PlayMpegAudio`, sdk/src/audio/wma_player.cpp): FFmpeg's MPEG audio parser and
  float MP3 decoder; on the Switch their flags turned on in `config_switch_aarch64.h` (the sources were built already,
  the overlay's codec and parser lists name them).
- `xmp_title_over_system` (on): PGR3 sets the playback controller to (0, 0) as its front end starts, then plays its
  playlists; the SDK took controller 0 as the system's and refused. Read with the XDK's constants (title 0, system 1)
  it is the title taking control; the SDK's enum looks inverted (a handoff for the base).
- `xmp_volume_override` (1.0 here): PGR3 calls `XMPSetVolume(0.0)` once before it plays; taken as a linear gain that
  muted the music the console plays audibly. A per-game choice (the base: -1, the title's value).
- Measured on the PC (`xmp_dump_pcm`, 46 s of the front end's MP3): RMS -14.9 dBFS, peak 0.72; the race's playlist
  (`Layer1\HardRock\LittleSister.wma`, `Layer1\AltRock\Helicopter.wma`: WMA v2, 44.1 kHz, 160 kbit/s) decodes. Not
  listened to; the Switch build carries the same code (not yet run there).

An Opus stand-in for WMA would be a new kind (the base has none): the player would read `NAME.wma.x` when present.

## LZ4 packing: measured, no gain (2026-12-01)

`tools/lz4b_pack.py pack --level 9 --block 262144` (the installer's LZ4 HC 9 in 256 KB blocks) on samples, written to
out/ and deleted:

| File | Size | Packed | Of the original |
|---|---|---|---|
| `Game\Areas\Garage_01_sunny.stream2` | 32.2 MB | 31.9 MB | 99.3 % |
| `Game\Areas\Nurburgring_game.pak` | 49.8 MB | 48.6 MB | 97.5 % |
| `W12.pak_hrd` | 2.17 MB | 2.14 MB | 99.0 % |

The game's data is compressed already: by the guide's 95 % rule none of it is packed. What would make the game
smaller is re-encoding: the Bink movies to H.265 (about -420 MB, blur-nx's and kameo-nx's path: a hook on the game's
own Bink decoder, this game's Bink version to check) and the music to Opus (about -300 to -400 MB for the WMA radio,
-35 MB for the MP3: the player is the port's own now, so an `NAME.opus` beside `NAME.wma` read by it would be the
simplest stand-in; the SDK's FFmpeg has no Opus decoder, libopus is in the base for .xmo).

## Not done yet

No file was re-encoded or packed: the PC and Switch runs come first. Free disk on D: was 9.4 GB on 2026-12-01 03:40
(the other ports' too), short for a whole re-encoded copy of the game folder (the guide's rule: never pack a linked
folder in place).
