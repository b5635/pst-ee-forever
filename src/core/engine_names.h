// SPDX-License-Identifier: GPL-2.0-or-later
// Names and numbers as the engine's files have them. Pure: tests/unit/test_engine_names.cpp.
#pragma once
#include <cctype>
#include <string>

namespace pstf {

// An 8 byte resource name in upper case, "" when it is not one. Mods use more than letters, digits and '_' (the areas of Blizzard in
// Baator are ARG-00 and so on), so everything goes that a file name can hold. We build paths from these: no separators, no dot.
inline std::string ResName(const char* name, int size = 8) {
  std::string s;
  for (int i = 0; i < size && name[i]; ++i) {
    const unsigned char c = static_cast<unsigned char>(name[i]);
    if (c <= 0x20 || c >= 0x7F || std::string("<>:\"/\\|?*.").find(static_cast<char>(c)) != std::string::npos) return "";
    s += static_cast<char>(std::toupper(c));
  }
  return s;
}

// The RESDATA.INI section of an animation id: 0xF024 is [36], 0xF22E is [558]. Never by the low byte alone: 0xF124 is another mod's
// creature, and it burned like Ignus, [36]. Ids below 0xF000 (sections themselves, BG2's bodies) stay as they are.
constexpr int AnimSection(int anim_id) { return anim_id >= 0xF000 && anim_id <= 0xFFFF ? anim_id - 0xF000 : anim_id; }

// CGameArea::GetTintColor blends the light map's cell under a point with the next one across and down. For a 24 bit map
// CResBitmap::GetPixelColor (win 14047E85E, lin 64E1D0) lets one row too many through and reads in front of the picture, now and then
// a crash. The nearest coordinate whose next cell is still inside; -1 = the map has no two cells that way.
constexpr int LightMapInside(int v, int cell, int cells) {
  if (cell <= 0 || cells < 2) return -1;
  const int last = (cells - 1) * cell - 1;
  return v < 0 ? 0 : v > last ? last : v;
}

}  // namespace pstf
