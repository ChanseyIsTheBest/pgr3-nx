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
