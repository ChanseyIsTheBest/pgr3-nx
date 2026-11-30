# Project Gotham Racing 3 port: progress log

Times are AEST. Shared with the Poker Smash, ilomilo, S&SASR and Ridge Racer 6 / base sessions (builds and Ryujinx taken
in turns, announced).

| When | What |
|---|---|
| 11-30 22:40 | Read the base's docs (README, building, katamari-notes, xdk-notes, codegen crash fixes); the disc extracted (848 files), the title update extracted (`default.xexp`, `gw.xexp`). |
| 11-30 22:55 | `pgr3-nx` made from the base's files (7455b9c9); the untracked build inputs copied; `app/assets` a junction to the game. |
| 11-30 23:00-23:15 | Code generation: the update applied (0.0.5.4), two declared functions, sweeps (53 + 31), setjmp/longjmp, the register diet audited. |
| 11-30 23:15-23:35 | Katamari's game layer out (ssasr-nx's strip), the tomls rewritten for PGR3, a placeholder icon. |
| 11-30 23:35-00:30 | Renut at XDK 2.0.2099: rr6-nx's XDK 2135 layer merged three-way into the base's d3d files; hooks moved from RR6's addresses to PGR3's (234 by signature, 10 with the address mask, 6 by state-table rows, 4 by alignment, Swap by hand). |
| 12-01 00:30 | ro_constants / flush_mode_flow / crt_signatures: the PE header's ImageBase (0x00400000 in this XDK) normalised. |
| 12-01 00:30-01:20 | PC build; runs: the audio worker's FPSCR (xthread), the ring-segment allocator, predicated tiling (Begin/EndTiling, SetPredication), Swap's front buffer shadow, NORMAL2 at location 29, XDK 2099's buffer headers (Lock / Unlock / fences). Logos, intro, music and the 2D front end run; the 3D front end presents black. |
| 12-01 00:40-01:30 | Geometry Wars: generated as its own module (`tools/gw_codegen.py`), sweeps, 248 hook twins (`tools/gw_renut_hooks.py`), the title switch (`src/pgr3_title.cpp`, `xam_relaunch_titles`). |
| 12-01 01:30-01:55 | The black 3D front end: its draws had a zero-width scissor and a window offset of -16384. Nine XDK 2099 functions the game calls were unhooked and wrote the 2099 device layout: SetScissorRect, the boolean constants, float constants written into the ring (the vertex shader's matrices), InsertFence, IsFencePending, InsertCallback, SynchronizeToPresentationInterval, Acquire / ReleaseThreadOwnership: bound. |
| 12-01 02:00-02:25 | Still black: Reset's frame buffer remake set 2099's flag byte over Renut's window offset (-16384); ClearF, Reset, Begin/EndZPass and the occlusion query bound too. The front end, the garage and a London street race draw (the menu presses of the input script reach the race). |
| 12-01 02:25-02:42 | Races: the trees' leaves were grey or wrongly textured squares: sub_823CA040 is SetPixelShaderConstantB (Renut's layout), not a 256-bit array with the vertex half first. Fixed: the race looks right. Calling-convention censuses clean. |
