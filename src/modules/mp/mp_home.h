// SPDX-License-Identifier: GPL-2.0-or-later
// Pure: the game's own user folder name, from engine.lua beside the exe (`engine_name = "..."`, read by the engine's
// initEngineSettings; the folder is Documents\<engine_name>). A second copy of the game has its own name there.
// Unit test: tests/unit/test_mp.cpp.
#pragma once
#include <string>

namespace pstf::mp {

constexpr const char* kDefaultEngineName = "Planescape Torment - Enhanced Edition";

// The last uncommented `engine_name = "x"` (as Lua runs it), or the default when there is none. A name that could leave
// the Documents folder (a slash, a colon, "..") is refused: "".
inline std::string EngineName(const std::string& lua) {
  std::string name = kDefaultEngineName;
  size_t a = 0;
  while (a < lua.size()) {
    size_t e = lua.find('\n', a);
    if (e == std::string::npos) e = lua.size();
    const std::string l = lua.substr(a, e - a);
    a = e + 1;
    size_t p = l.find_first_not_of(" \t");
    if (p == std::string::npos || l.compare(p, 11, "engine_name") != 0) continue;
    p = l.find_first_not_of(" \t", p + 11);
    if (p == std::string::npos || l[p] != '=') continue;
    p = l.find_first_not_of(" \t", p + 1);
    if (p == std::string::npos || (l[p] != '"' && l[p] != '\'')) continue;
    const size_t q = l.find(l[p], p + 1);
    if (q != std::string::npos) name = l.substr(p + 1, q - p - 1);
  }
  if (name.empty() || name.find_first_of("/\\:") != std::string::npos || name.find("..") != std::string::npos) return "";
  return name;
}

}  // namespace pstf::mp
