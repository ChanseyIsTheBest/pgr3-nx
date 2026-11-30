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
| 12-01 02:42-03:35 | Geometry Wars: setjmp/longjmp declared (libjpeg's error exit), Present, GetTexture, SetBlendState, the primary-ring writers and its display reset bound; it boots and draws at 60 fps but its main pass goes to a misread surface (16x64). The cabinet fails safely: a relaunch into it starts PGR3 again (`--pgr3_geometry_wars=true` runs it). |
| 12-01 03:00-03:45 | The Switch: the shader package (312 of 313: `ps_807A8326331013D0`, 51,031 lines of GLSL from a 3 KB shader, never seen drawn, stopped after 29 min of uam at 2.6 GB) and the NRO (45.5 MB). |
| 12-01 03:46-03:50 | Ryujinx (ryu1, 240 s): logos, intro, the 2D front end (career menu, championship select with its Bink video wall) at 59-60 fps; the 3D garage waited on run-time uam compiles of a 508 KB pixel shader's variants (47 s each in the emulator): the DKSH cache next. |
| 12-01 03:50-04:00 | The music: the radio's title playlists were never played ("System playback is enabled!"): hexic2-nx's WMA v2 player taken (7fdd485e), and `xmp_title_over_system` (PGR3 sets the system client, then plays its playlists). The media survey (docs/pgr3-media.md). |
| 12-01 04:05-04:15 | The DKSH cache (412 variants, 21.8 MB, 0 failed); Ryujinx (ryu2, 360 s): the 3D garage draws (the emulator's fresh profile), no run-time compile waits. |
| 12-01 04:15-04:28 | The music plays on the PC: WMA (radio) and MP3 (front end) through XMP title playlists; PGR3's XMPSetVolume(0) overridden (measured -14.9 dBFS). |
| 12-01 04:26-04:45 | The census run (660 s to a London race): CG-13 met denormals in 44 of 65 windows (one getter, unclassified: the user's decision); near-exact #1 #5 #17 clear, #2 #41 #42 not; the guest rounds up / down (1.15 M writes): fp_sign_ops OFF; threading: only kernel_handle_lookup_striped has work; the four log keys and SMAA's anchor set; hook argument registers checked (GPR allocation fixed). docs/pgr3-near-exact.md. |
| 12-01 04:45-05:05 | PC and Switch rebuilt (fp_sign_ops OFF); kernel_handle_lookup_striped's check runs clean (PC striped1, Ryujinx ryu3: the music plays there too, 60 fps in the front end, the showroom reached with the emulator's fresh profile): on in the built-in settings. |
| 12-01 05:05-05:15 | Machine copies: a PC profile (banjo_pc_profile_s, 160 s to a race): 1,160 guest functions sampled, 860 taken into localized_bulk.txt (tools/pc_hot_bulk.py); code generation and the PC build with them, then a PC verify. |
