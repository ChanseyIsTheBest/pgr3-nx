# Project Gotham Racing 3 + Geometry Wars on the Switch and PC: the report (draft, 2026-12-01)

The port: D:\projectgothamracing3\pgr3-nx (git, local commits only, the noreply address; nothing pushed). Title
4D5307D1, PAL disc, title update 5 (0.0.5.4) applied by the generator to both executables. Base: renut_nx_ultimate_base
7455b9c9 (its files, not its history). Nothing has run on the console (your word first); every Switch result below is
Ryujinx's.

## What works

| | PC (Vulkan) | Ryujinx (the NRO) | Console |
|---|---|---|---|
| Boot, logos, intro | yes | yes (the intro from H.265, decoded on the CPU) | not run |
| The front end (2D, 1280x720) | yes | yes, 59-60 fps | |
| The 3D front end, garage, showroom (1024x600) | yes | yes (4-6 fps in the emulator) | |
| Races | yes, five cities checked against the emulated GPU; the game's own 30 fps | yes: a Tokyo race, about 9 game frames a second docked at 1080 (the emulator) | |
| The music (radio WMA, front end MP3) | yes (the originals; Opus needs libopus-0.dll beside renut.exe) | yes, from the Opus stand-ins | |
| The movies (Bink) | yes (the originals; the PC build has no H.265 decoder) | yes, 41 of 43 from H.265 (2 stay Bink) | |
| The sun glare | the old "1 sample" answer (always drawn) | counted on the GPU: hidden behind buildings (374 of 1,600 counts 0) | |
| Geometry Wars (gw.xex) | yes, from the cabinet and back | yes (started by the relaunch file) | the relaunch is a console test |

## Measurements

- **The NRO**: 53,801,373 bytes (every shader built in); the DKSH cache 23,137,380 bytes (1,713 variants, 0 failed).
- **The shaders**: 313 of 313 (106 vertex, 207 pixel, plus run-time variants); none over 300 KB of GLSL now (34 rewritten
  without switch fall-through; the worst was 51,031 lines, now 3,608).
- **The game folder**: 6.0 GB as extracted -> 5.0 GB packed (850 files): the movies 638.9 -> 215.9 MB (H.265, mean PSNR
  40.9 dB on the intro, ZXC-packed), the music 1,123.2 -> 656.1 MB (Opus 96 kbit/s), LZ4 on the rest 4,594 -> 4,463 MB
  (97.1 %: the game's data is compressed already).
- **Decode cost** (Ryujinx, the CPU decoders): an H.265 movie's first frame 431 ms in the emulator (NVDEC on the
  console: not measured); Opus 67 s of music decoded in 842 ms (about 1.3 % of a core in the emulator).
- **PC speed**: uncapped 72-98 game frames a second in a race; at the game's 30 (`frame_cap = "Game"`) 24-29 on a
  vsynced window (its release aligns to the refresh). The console decides the Switch's.
- **Machine copies**: 860 hot functions from a PC profile, 858 verified (270.5 M calls compared), 4 off (NaN-sign
  differences). Console profile: not taken.
- **The near-exact census** (docs/pgr3-near-exact.md, one London race): #1, #5, #17 cleared; #2, #41, #42 not;
  fp_sign_ops OFF (the game rounds up / down 1.15 M times); CG-13 below.

## The big fixes (docs/pgr3-notes.md has each with its evidence)

- Renut taught XDK 2.0.2099: rr6-nx's 2135 layer merged, hooks moved by signature; then the 2099 functions the game
  calls that wrote the 2099 device layout over Renut's (Katamari's): SetScissorRect, SetPixelShaderConstantB, the
  ring-written float constants, InsertFence / IsFencePending / InsertCallback, ClearF, Reset (its flag byte over the
  window offset: the black 3D front end), Begin/EndZPass, the occlusion queries, SetShaderGPRAllocation's flags.
- Geometry Wars as a second generated module in the same program; setjmp/longjmp declared; its Present,
  GetRenderTarget, SetBlendState and primary-ring writers bound; the relaunch between the two executables.
- The SDK: the host threads' FPSCR, title playlists (WMA from hexic2-nx, MP3 added, Opus stand-ins), the PE image base
  in three tools.
- Today's requests: real occlusion queries for the glare (and the console's GetData answer for a never-issued query);
  H.265 movies through the game's own Bink; Opus music; the packed folder; the game's own frame interval; the
  blown-up shaders rewritten; **uam's register allocator fixed** (a use-after-free that crashed a Tokyo race's load
  in Ryujinx and would have on the console).

## The package

D:\projectgothamracing3\builds\2026-12-01_1638_pgr3_switch_0.2.1: `COPY_TO_SD_switch_pgr3-nx` (the NRO, the DKSH
cache, pgr3.toml and eight settings files, an empty game_root to fill), README.txt, the ELF and the source
(source_9bd6630ced58.tgz). The game's files go in game_root (the packed folder D:\projectgothamracing3\game_packed, or
the plain extraction). Game data is in neither the package nor git.

## Decisions for you

1. CG-13 (one flush mode, ON in the base's Switch build): its census met denormals in 44 of 65 windows, 97 % at one
   float getter (`sub_823A12E0`) whose meaning is unknown. Keep ON (the base's default, ~764,000 fewer FPSCR switches a
   second) or turn OFF for exactness.
2. The glare's sample counts are in the console's units by calculation (render scale² and one host sample against the
   game's MSAA divided out), not measured against a console: the first console run should look at the sun behind a
   building.
3. Relaxed floats (a picture change), the installer's publication, any git push: yours.
4. Done since your requests: the sun glare's queries counted on the GPU on the Switch (renut_occlusion_real; the PC
   keeps "1 sample"); the movies as H.265 and the music as Opus (96 kbit/s, your choice), both checked in Ryujinx; the
   packed game folder (ZXC movies, LZ4 the rest: 6.0 -> 5.0 GB); the stalled shader and 33 more fixed (313 of 313);
   uam's crash fixed in the compiler; PGR3 at its own 30 fps (frame_cap "Game", your choice "Keep 30 fps"), which
   brought back its speed motion blur.

## What's next

- The console, when you say: the package as it is, then a profile there for a second batch of machine copies and the
  console's own frame times (Ryujinx's speed says nothing about them).
- The sound effects (119 XACT wave banks, 140 MB) as `.xmop` Opus: the base's path, once their codec is listed.
- Areas not played on the PC may hold run-time shaders the dump has not seen (the game assembles 18 vertex shaders);
  more PC runs (night, weather, the other cities' routes) before a release.
- The census in more scenes (one London race so far).

## Handoffs for the base

D:\projectgothamracing3\out\handoffs (README.md lists each): 01 host threads' FPSCR, 02 the PE image base in three
tools, 03 shader containers version 0x0E, 04 NORMAL2's vertex input, 05 relaunching another executable, 06 title
playlists (WMA / MP3, the XMP controller enum looks inverted), 07 scan tools for a new XDK, 08 real occlusion queries
read before they are issued, 09 Ogg Opus song stand-ins, 10 `input_script` presses counted in controller reads, 11
SPIRV-Cross's fall-through blow-up, 12 **uam's register allocator use-after-free** (the base's own Switch builds carry
the same compiler), 13 `frame_cap` "Game" (the game's own presentation interval), 14 `XamLoaderLaunchTitle`'s
launch path read from freed memory (a base bug the patches' compile check found). The set for the base's current
commit: out\handoffs\for_base_e471b444 (rebased onto e471b444, 06 merged with port 472, the base's defaults; every
changed file syntax-checked with the base's flags; sent to you at 21:15).

(To be completed at 22:37.)
