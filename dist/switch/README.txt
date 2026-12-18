pgr3-nx: Project Gotham Racing 3 (Xbox 360, title 4D5307D1, title update 5) on the Nintendo Switch
==================================================================================================

A ReXGlue static recompilation on the renut-nx ultimate base: its SDK fork, its post-codegen CPU passes and reNut's
Direct3D-level renderer on plume's deko3d back end (no NVK, no PM4 ring, no EDRAM model), taught Direct3D 9 of XDK
2.0.2099 (this game's). Your own game files are needed; nothing of the game is in this package except the recompiled
code and the compiled shader cache.

Credits: reNut's renderer by masterspike52 (its author permits its reuse in these ports), the ultimate base and the ports
whose fixes it carries (docs/ultimate-fixes.md), renut-nx, sa2-nx (input, CPU items), NetherSX2_nx by NaGaa95 (the
four-core layout, MIT), battd_nx (the GPU arena), bejeweled3-nx and the zuma ports (the hot-function method), rr6-nx
(Renut at an XDK this old), hexic2-nx (the WMA title-playlist player), kameo-nx, blur-nx, rr6-nx and culdcept-nx (the
Bink movies as H.265, the NVDEC decoder), Gears-NX (real occlusion queries, the base's port 395), MAKO Scaler by
Eugenio Segala and contributors (the MAKO upscale filter, GPL-3.0-or-later). GPL-3.0 where the sources are.

SD card layout
--------------
sdmc:/switch/pgr3-nx/pgr3-nx.nro          the program
sdmc:/switch/pgr3-nx/pgr3.toml            settings, the only toml the NRO reads (see "The tomls")
sdmc:/switch/pgr3-nx/deko3d_shaders.bin   the prebuilt shader cache (compiled from this port's shaders)
sdmc:/switch/pgr3-nx/game_root/           the disc's files: default.xex, gw.xex, Game/, UI/, GeometryWars/,
                                          Materials/ ... with title update 5's default.xexp and gw.xexp beside the
                                          .xex files (extract the update's package; the ISO itself is not read)

The tomls
---------
The settings are compiled into the NRO (app/pgr3_switch_defaults.toml), and it reads one file over them: pgr3.toml.
A toml under any other name does nothing, so to use one of these, copy it over pgr3.toml.

In configs/:
renut.toml        the built-in settings with logs, profiler and diagnostics on (720 lines handheld, 1080 docked).
renut_play.toml   the same with the diagnostics off (for playing).
renut_ab.toml     the same with an in-run A/B list.
the others        options that change the picture, one key away from renut.toml each, for you to decide on.

What works (2026-12-01)
-----------------------
PC: the logos, the intro, the front end, the garage and races in all five cities (Tokyo, Las Vegas, New York, London,
the Nurburgring) draw as the SDK's emulated GPU draws them (compared frame by frame); the music plays (the radio's WMA
and the front end's MP3, through XMP title playlists); Geometry Wars runs from the garage's arcade cabinet and returns.
Ryujinx (the emulator): the front end, the 3D garage, the Playtime menus to a race's loading screen; Geometry Wars;
the movies from H.265 and the music from Opus (a game folder made as below). Not run on a console.

Smaller game files (optional)
-----------------------------
The program also reads re-encoded stand-ins beside the game's files, made from your own copy with the port's tools
(they are never shipped): NAME.bik.hevc[.lz4b] (the movies as H.265, 639 -> 216 MB; NVDEC decodes them), NAME.wma.opus
and NAME.mp3.opus (the music as Opus at 96 kbit/s, 1,123 -> 656 MB) and NAME.lz4b (LZ4-packed data). A game folder with
all of them: 6.0 -> 5.0 GB (tools/pgr3_movies_hevc.py, tools/pgr3_music_opus.py, tools/pgr3_pack_game.py). A plain
NAME beside a stand-in still works; the plain disc folder needs none of this.

Frame rate
----------
frame_cap = "Game" (pgr3.toml, the default): the game's own pace, 30 frames a second as on the Xbox 360 (PGR3 asks
D3D for every second refresh; its speed motion blur is made for it). "Off": up to 60, smoother, the motion blur
weaker. Geometry Wars runs at the display's rate either way.

Known differences
-----------------
- The sun glare's occlusion queries are counted on the GPU (renut_occlusion_real, on), a frame or two later than the
  console's one (checked in the emulator: the counts reach the game every few frames); the PC answers "1 sample" as
  before (docs/pgr3-notes.md).

Profiling
---------
The ELF (pgr3-nx.elf) and the source snapshot (source_<commit>.tgz) are the ones this NRO was built from: a console
profile (rex_profile.log, switch_profile_stacks) maps to source lines with them.
