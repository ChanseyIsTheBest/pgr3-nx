<p align=center><img src="docs/icon.jpg" width=256 alt=""></p>

<h1 align=center>pgr3-nx</h1>

<p align=center>Project Gotham Racing 3 (Xbox 360) on the Nintendo Switch, as homebrew.<br>
Version 1.0.0 by ChanseyIsTheBest.</p>

## Install

Use the web installer with your own copy of the game (the PAL disc) and Title Update #5; the three DLC car packs are
optional:
**https://chanseyisthebest.github.io/pgr3-nx-installer/**

It makes the whole `switch/pgr3-nx/` folder for your SD card, in your browser: nothing is uploaded. The NRO alone is on
the [releases page](https://github.com/ChanseyIsTheBest/pgr3-nx/releases), for updating an installed copy.

## Features

- The whole game with Title Update #5, Geometry Wars: Retro Evolved, and the DLC car packs (27 cars) when you have them.
- A native Switch renderer: the 3D image at 720 lines handheld and docked (1.2x the Xbox 360's 600), docked with 4x
  MSAA and SMAA, handheld with SMAA, at the game's own 30 frames a second.
- The game menu (hold A+B+X+Y+L+R): resolution for each mode, frame cap, MSAA and SMAA for each mode, motion blur
  quality (High, Low or Off), the right stick as an analog accelerator, brightness and the button layout.
- Built with PGO and LTO, trained on a race in each of the five cities; logging off except crash reports.

## Building

This repository holds no game files: the build makes the recompiled code and the shaders from your own copy. About
twenty of the game's hottest functions have hand-written native versions here (`app/src/cpu/hot`).
See [docs/building.md](docs/building.md); every finding of this port is in [docs/pgr3-notes.md](docs/pgr3-notes.md).

## Credits

- **ChanseyIsTheBest**: this port and the base it is built on,
  [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base), and the ports whose fixes and
  tools it carries ([docs/ultimate-fixes.md](docs/ultimate-fixes.md)): [renut-nx](https://github.com/ChanseyIsTheBest/renut-nx),
  [sa2-nx](https://github.com/ChanseyIsTheBest/sa2-nx), [blur-nx](https://github.com/ChanseyIsTheBest/blur-nx),
  [rr6-nx](https://github.com/ChanseyIsTheBest/rr6-nx), [sasrt-nx](https://github.com/ChanseyIsTheBest/sasrt-nx),
  [ssasr-nx](https://github.com/ChanseyIsTheBest/ssasr-nx), NetherSX2_nx, battd_nx and the bejeweled3-nx / zuma ports.
- **reNut and [masterspike52](https://github.com/masterspike52/reNut)**: Renut's Direct3D-level renderer (reused with
  its author's permission).
- **[Tom Clay](https://github.com/rexglue/rexglue-sdk)**: the ReXGlue SDK, built on the work of the
  **[Xenia](https://xenia.jp)** team.
- **[StevensND](https://github.com/StevensND/nfsmw-nx)**, **[nebadasSwifty](https://github.com/nebadasSwifty/masseffect-nx)**,
  **[hedge-dev](https://github.com/hedge-dev/XenosRecomp)**, **[plume](https://github.com/renderbag/plume)**,
  **[deko3d](https://github.com/devkitPro/deko3d)** and **[uam](https://github.com/devkitPro/uam)** by fincs,
  **[devkitPro](https://devkitpro.org)**, **[switchbrew](https://github.com/switchbrew/libnx)**,
  **[KhronosGroup](https://github.com/KhronosGroup/SPIRV-Cross)**, and the other libraries in
  [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Legal

No affiliation with Bizarre Creations, Microsoft or Nintendo. Project Gotham Racing is a trademark of Microsoft; the
cars and brands in the game are trademarks of their owners. You must provide your own legally obtained copy of the
game. Running homebrew requires custom firmware, which violates Nintendo's terms of service and can get a console banned.

The source code is under the GPL-3.0 License ([LICENSE](LICENSE)), like the ports it builds on; the SDK keeps its
BSD-3-Clause license ([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).
