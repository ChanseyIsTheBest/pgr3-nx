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

bool CommandLineHas(const char* text) {
#if defined(_WIN32)
  const char* line = GetCommandLineA();
  return line && std::strstr(line, text);
#elif defined(__SWITCH__)
  for (int i = 1; i < __system_argc; ++i)
    if (__system_argv[i] && std::strstr(__system_argv[i], text)) return true;
  return false;
#else
  return false;
#endif
}

bool CommandLineAsksForGeometryWars() {
  return CommandLineHas("--pgr3_title=gw");
}

// pgr3-nx (2026-12-01): whether the arcade cabinet's launch of gw.xex runs it. Off until Geometry Wars drew right here
// (the cabinet then started PGR3 again); on since its render target, blend state and Present were bound
// (docs/pgr3-notes.md, "Geometry Wars"). --pgr3_geometry_wars=false on the command line brings the fail-safe back (the
// choice is made before the tomls are read, so the command line is what counts).
bool GeometryWarsReady() {
  return !(CommandLineHas("--pgr3_geometry_wars=false") || CommandLineHas("--pgr3_geometry_wars=0"));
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
    if (title == Title::kGeometryWars && !GeometryWarsReady()) {
      // The fail-safe: the game again, as when gw.xex's player quits (sub_820BE5B8: XamLoaderSetLaunchData("GW", 2),
      // then GAME:\default.xex). default.xex imports no XamLoaderGetLaunchData: it starts afresh (logos, intro), and
      // the cabinet saved its progress before the launch (sub_823750B8). The launch data PGR3 left for gw.xex
      // (relaunch.bin, beside relaunch_title.txt) has no reader then: removed.
      std::remove((rex::filesystem::GetExecutableFolder() / "relaunch.bin").string().c_str());
      title = Title::kGame;
      why += "; --pgr3_geometry_wars=false: the game again (the fail-safe)";
    }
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
