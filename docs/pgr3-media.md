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

## The music as Opus (2026-12-01, the user: "WMA -> Opus ... please do this")

- `tools/pgr3_music_opus.py GAME OUT --kbps 96`: every song as `NAME.wma.opus` / `NAME.mp3.opus`, Ogg Opus made by
  ffmpeg's libopus, 48 kHz stereo VBR at 96 kbit/s (the WMA are 160 kbit/s WMA v2, the MP3 256 kbit/s); a file whose
  Opus is not smaller would stay as it is (none). 209 songs, 1,123.2 MB -> 656.1 MB (-467 MB). The first set, 112 kbit/s
  for the WMA and 128 for the MP3, gave 770.9 MB; the user expected more and chose 96 ("just go with 96kb its fine").
  Signal-to-distortion against the WMA's own decode (ffmpeg `asdr`, `Layer1\HardRock\LittleSister.wma`, whole song):
  18.4 / 17.4 dB at 96 against 19.7 / 18.8 dB at 112 (a perceptual codec is not judged by it: a check that nothing
  broke, not a listening test).
- The player: `XmpApp::PlayActiveSong` (sdk/src/kernel/xam/apps/xmp_app.cpp) opens `NAME.opus` when it is there, else
  `NAME`; `WmaPlayer::PlaySong` sees `OggS` and plays it with `PlayOggOpus` (sdk/src/audio/wma_player.cpp): the Ogg
  pages, the OpusHead's channels and pre-skip, each packet decoded by the audio library's own libopus wrapper
  (`xmo_opus.h`: static libopus on the Switch; libopus-0.dll beside renut.exe on a PC, silence without it), through the
  same resampler and ring as WMA and MP3. The game only hands XMP the names its `TitlePlaylists.ini` lists, so no file
  system kind was needed: a stand-in is a plain file and the original can be left out.

## The movies as H.265 (2026-12-01, the user: "Bink -> H.265 ... please do this")

- `tools/pgr3_movies_hevc.py GAME OUT`: `tools/bik_hevc_pack.py` (kameo-nx's ladder: NVENC, CQ 32 down until the mean
  PSNR reaches 40 dB; kept Bink when the H.265 needs 90 % of the video or more), each checked (`--check`: every byte
  outside the video data as it was, every tag in place, the PSNR), then ZXC-packed (`out/zxcb_pack.exe`, level 7, 512 KB
  blocks) as `NAME.bik.hevc.lz4b`. 43 movies, 638.9 MB -> 215.9 MB: 41 H.265 (intro.bik 181.5 -> 63.7 MB, mean PSNR
  40.9 dB, worst sampled frame 34.3 dB), 2 kept Bink (`awaiting_transmission.bik`, `awaiting_small.bik`: 99 % and 93 %).
- The player: kameo-nx's Bink hook (app/src/cpu/pgr3_bink_hevc.cpp, credit kameo-nx, blur-nx, rr6-nx, culdcept-nx) on
  this game's Bink library: the raw hook on the video decode `sub_824F9E48` (Kameo's `sub_8270FF98`: the same
  BINKFRAMEBUFFERS), the bulk copy of its only caller `sub_824F3188` off. A tagged frame is decoded from H.265 into
  Bink's own frame buffers (the Switch's NVDEC through nxvideo; `pgr3_hevc_nvdec = false` decodes in software, for
  Ryujinx); an untagged frame (a movie left Bink) goes to Bink. The PC build has no H.265 decoder: a folder with the
  stand-ins shows those movies blank there (the plain disc folder is the PC's).

## The packed game folder (2026-12-01, the user: "zxc compress movies and L4Z compress everything else anyways")

`tools/pgr3_pack_game.py GAME MOVIES MUSIC DEST` makes the folder an installer would: the movies' stand-ins (ZXC), the
songs' stand-ins (originals left out), default.xex, gw.xex and the update's .xexp as they are, files under 64 KB as they
are, and everything else LZ4-packed (`tools/lz4b_pack.py`, HC 9, 256 KB blocks) whether it saves or not, the user's
choice over the guide's 95 % rule. Kept files are hard links. Made at D:\projectgothamracing3\game_packed (game data:
never committed or shared): 6.0 GB -> 5.0 GB (with the 96 kbit/s music). LZ4 on 383 files: 4,594.3 MB -> 4,463.1 MB (-131 MB, 97.1 %).

## Checked in Ryujinx (2026-12-01, run ryupack1: the packed folder, 400 s)

The emulator's game folder pointed at game_packed (its `game_root` junction, put back after). Movies: 11 opened from
their ZXC-packed H.265 stand-ins (MS_Games, Dolby_Digital, intro: 3,961 frames, in_london / in_nurb / in_nyc / in_tokyo /
in_vegas / in_world, vidwall-1, load_air), decoded on the CPU (`pgr3_hevc_nvdec = false`: Ryujinx has no H.265 NVDEC;
the first frame 431 ms there), no frame failed. Music: the front end's and the showroom's MP3 and the race's radio
(`Layer2\HipHop\DrUmz.wma`) played from their Opus stand-ins ("Ogg Opus, 2 channels, pre-skip 312"; 67 s decoded in
842 ms). The LZ4-packed data loaded through the menus to the race's loading screen. Not reached in 400 s: the race
itself (the emulator's 3D speed), so the glare's queries were not exercised there.
