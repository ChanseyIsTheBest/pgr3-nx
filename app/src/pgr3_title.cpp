// pgr3-nx (2026-12-01): which of Project Gotham Racing 3's two executables this process runs (pgr3_title.h).

#include "pgr3_title.h"

#include <cstdio>
#include <cstring>
#include <string>

#include <rex/filesystem.h>
#include <rex/logging.h>

#include "generated/renut_init.h"  // PPCImageConfig: default.xex

#if defined(_WIN32)
#include <windows.h>
#endif
#if defined(__SWITCH__)
extern "C" char** __system_argv;
extern "C" int __system_argc;
#endif

#include <rex/cvar.h>

#if PGR3_GEOMETRY_WARS
// app/generated_gw/gw_init.cpp (tools/gw_codegen.py names it GwPPCImageConfig).
extern const rex::PPCImageInfo GwPPCImageConfig;
#endif
// sdk/src/kernel/xam/xam_info.cpp: the other executables this program carries (XamLoaderLaunchTitle starts the program
// again with one of them).
REXCVAR_DECLARE(std::string, xam_relaunch_titles);

namespace pgr3::title {
namespace {

// The file the SDK's loader writes beside the program (sdk/src/kernel/xam/xam_info.cpp, RelaunchTitleFile).
std::string RelaunchTitleFile() {
  return (rex::filesystem::GetExecutableFolder() / "relaunch_title.txt").string();
}

bool CommandLineAsksForGeometryWars() {
#if defined(_WIN32)
  const char* line = GetCommandLineA();
  return line && std::strstr(line, "--pgr3_title=gw");
#elif defined(__SWITCH__)
  for (int i = 1; i < __system_argc; ++i)
    if (__system_argv[i] && std::strstr(__system_argv[i], "--pgr3_title=gw")) return true;
  return false;
#else
  return false;
#endif
}

Title Decide() {
#if PGR3_GEOMETRY_WARS
  // The loader's list: gw.xex is carried (unless a toml names something else).
  if (REXCVAR_GET(xam_relaunch_titles).empty())
    REXCVAR_GET(xam_relaunch_titles) = "gw.xex";
#endif
  Title title = Title::kGame;
  std::string why = "the game";
  const std::string file = RelaunchTitleFile();
  if (FILE* f = std::fopen(file.c_str(), "rb")) {
    char name[260] = {};
    const size_t n = std::fread(name, 1, sizeof(name) - 1, f);
    std::fclose(f);
    std::remove(file.c_str());
    name[n] = 0;
    std::string s(name);
    for (auto& c : s) c = char(std::tolower(unsigned(c)));
    if (s.find("gw.xex") != std::string::npos) title = Title::kGeometryWars;
    why = "relaunch_title.txt: '" + s + "'";
  } else if (CommandLineAsksForGeometryWars()) {
    title = Title::kGeometryWars;
    why = "--pgr3_title=gw";
  }
  std::fprintf(stderr, "[pgr3] starting %s (%s)\n",
               title == Title::kGeometryWars ? "Geometry Wars: Retro Evolved (gw.xex)" : "Project Gotham Racing 3 "
                                                                                          "(default.xex)",
               why.c_str());
  return title;
}

}  // namespace

Title Selected() {
  static const Title title = Decide();
  return title;
}

const rex::PPCImageInfo& ImageInfo() {
#if PGR3_GEOMETRY_WARS
  if (IsGeometryWars())
    return GwPPCImageConfig;
#endif
  return PPCImageConfig;
}

std::string XexPath() {
  return IsGeometryWars() ? "game:\\gw.xex" : "game:\\default.xex";
}

}  // namespace pgr3::title
