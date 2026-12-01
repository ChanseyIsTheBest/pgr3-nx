# Project Gotham Racing 3 + Geometry Wars on the Switch and PC: the report (draft, 2026-12-01)

The port: D:\projectgothamracing3\pgr3-nx (git, local commits only, the noreply address; nothing pushed). Title
4D5307D1, PAL disc, title update 5 (0.0.5.4) applied by the generator to both executables. Base: renut_nx_ultimate_base
7455b9c9 (its files, not its history).

## What works

| | PC (Vulkan) | Ryujinx (the NRO) | Console |
|---|---|---|---|
| Boot, logos, intro (Bink, the game's own decoder) | yes | yes | not run (your word first) |
| The front end (2D, 1280x720) | yes | yes | |
| The 3D front end, garage, showroom (1024x600) | yes | yes (4-6 fps in the emulator) | |
| Races (London street race) | yes, 45-60 fps | not reached in the emulator (its speed) | |
| The music (WMA radio, MP3 front end) | yes (measured, -14.9 dBFS) | yes | |
| Geometry Wars (gw.xex) | yes, from the cabinet and back | yes (started by relaunch file) | the relaunch is a console test |

## The big fixes (docs/pgr3-notes.md has each with its evidence)

- Renut taught XDK 2.0.2099: rr6-nx's 2135 layer merged, hooks moved by signature; then the 2099 functions the game
  calls that wrote the 2099 device layout over Renut's (Katamari's): SetScissorRect, SetPixelShaderConstantB, the
  ring-written float constants, InsertFence / IsFencePending / InsertCallback, ClearF, Reset (its flag byte over the
  window offset: the black 3D front end), Begin/EndZPass, the occlusion queries, SetShaderGPRAllocation's flags.
- Geometry Wars as a second generated module in the same program; setjmp/longjmp declared; its Present,
  GetRenderTarget, SetBlendState and primary-ring writers bound; the relaunch between the two executables.
- The SDK: the host threads' FPSCR, title playlists (WMA from hexic2-nx, MP3 added), the PE image base in three tools.

## Decisions for you

1. CG-13 (one flush mode, ON in the base's Switch build): its census met denormals in 44 of 65 windows, 97 % at one
   float getter (`sub_823A12E0`) whose meaning is unknown. Keep ON (the base's default, ~764,000 fewer FPSCR switches a
   second) or turn OFF for exactness.
2. Done since: the sun glare's queries counted on the GPU on the Switch (renut_occlusion_real; the PC keeps "1
   sample"); the movies as H.265 and the music as Opus (96 kbit/s, your choice), both checked in Ryujinx; the packed
   game folder (ZXC movies, LZ4 the rest: 6.0 -> 5.0 GB); the stalled shader fixed (313 of 313); PGR3 at its own 30 fps
   (frame_cap "Game", your choice "Keep 30 fps"), which brought back its speed motion blur (the five-city comparison).
3. Relaxed floats, the installer's publication: yours.

(To be completed at 22:37: measurements, package path, what's next, handoffs.)
