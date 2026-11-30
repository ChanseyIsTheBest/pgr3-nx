pgr3-nx: Project Gotham Racing 3 (Xbox 360, title 4D5307D1, title update 5) on the Nintendo Switch
==================================================================================================

A ReXGlue static recompilation on the renut-nx ultimate base: its SDK fork, its post-codegen CPU passes and reNut's
Direct3D-level renderer on plume's deko3d back end (no NVK, no PM4 ring, no EDRAM model), taught Direct3D 9 of XDK
2.0.2099 (this game's). Your own game files are needed; nothing of the game is in this package except the recompiled
code and the compiled shader cache.

Credits: reNut's renderer by masterspike52 (its author permits its reuse in these ports), the ultimate base and the ports
whose fixes it carries (docs/ultimate-fixes.md), renut-nx, sa2-nx (input, CPU items), NetherSX2_nx by NaGaa95 (the
four-core layout, MIT), battd_nx (the GPU arena), bejeweled3-nx and the zuma ports (the hot-function method), rr6-nx
(Renut at an XDK this old), hexic2-nx (the WMA title-playlist player). GPL-3.0 where the sources are.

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
PC: the logos, the intro, the front end, the garage and races (London tested) draw as on the console; the music plays
(the radio's WMA and the front end's MP3, through XMP title playlists).
Ryujinx (the emulator): the front end and the 3D garage draw; races not reached there yet. Not run on a console.

Known differences
-----------------
- The sun glare's occlusion is not measured (the game's occlusion queries answer "1 sample", as D3D does with no
  reports): docs/pgr3-notes.md.
- Geometry Wars (the garage's arcade cabinet) does not draw right yet: choosing it starts PGR3 again (as after a game of
  it on the console). --pgr3_geometry_wars=true runs it, for tests.
- One pixel shader of 313 (ps_807A8326331013D0, never seen drawn) is not in the shader package.

Profiling
---------
The ELF (pgr3-nx.elf) and the source snapshot (source_<commit>.tgz) are the ones this NRO was built from: a console
profile (rex_profile.log, switch_profile_stacks) maps to source lines with them.
