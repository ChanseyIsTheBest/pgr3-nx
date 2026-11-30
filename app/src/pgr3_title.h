// pgr3-nx (2026-12-01): which of Project Gotham Racing 3's two executables this process runs.
//
// The disc holds default.xex (the game) and gw.xex (Geometry Wars: Retro Evolved, which the garage's arcade cabinet
// starts). Both are generated into this one executable (app/generated: renut_*, app/generated_gw: gw_*, the shared
// helper names prefixed by tools/gw_codegen.py). The game starts Geometry Wars with XamLoaderLaunchTitle("GAME:\gw.xex")
// and one byte of launch data; Geometry Wars goes back with XamLoaderLaunchTitle("GAME:\default.xex") and its two bytes
// "GW". The SDK's loader (sdk/src/kernel/xam/xam_info.cpp, xam_relaunch_titles) leaves the launch data in relaunch.bin
// and the executable's name in relaunch_title.txt beside the NRO / exe and starts this program again; at its start
// Selected() reads (and removes) relaunch_title.txt. For tests, --pgr3_title=gw on the command line starts Geometry
// Wars directly.
#pragma once

#include <string>

#include <rex/image_info.h>

namespace pgr3::title {

enum class Title { kGame, kGeometryWars };

// Decided once, at the first call (RenutApp::Create).
Title Selected();
inline bool IsGeometryWars() { return Selected() == Title::kGeometryWars; }

// The generated image of the selected executable (PPCImageConfig or GwPPCImageConfig).
const rex::PPCImageInfo& ImageInfo();

// The guest path of the selected executable: "game:\default.xex" or "game:\gw.xex".
std::string XexPath();

}  // namespace pgr3::title
