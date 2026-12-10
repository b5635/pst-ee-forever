// SPDX-License-Identifier: GPL-2.0-or-later
// HD preloading, pure rules (no Windows, no engine, no GL): which files belong to a creature on the map, and how much
// video memory the HD frame cache may use. tests/unit/test_hires.cpp.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace pstf::hires {

// The three letters that name a creature's animation set inside a BAM name: DWLKHLMB -> "HLM" (prefix, 3-letter
// action, 3-letter creature, a last letter). Empty for a name that is not 8 letters long.
inline std::string AnimCode(const std::string& bam) {
  if (bam.size() != 8) return {};
  std::string c = bam.substr(4, 3);
  for (char& ch : c) ch = char(std::toupper(static_cast<unsigned char>(ch)));
  return c;
}

// RESDATA.INI: [N] = animation id; its BAM keys (walk=cwlkabs, attack1=dat1ann, ...) are 7 letters, the engine adds the
// last one. Animation id -> the creature codes of its BAMs (the Nameless One with a dagger: NOD and NOF, his fists).
// Sound, frame and scale keys are left out.
inline std::map<int, std::vector<std::string>> ParseAnimCodes(const std::string& ini) {
  std::map<int, std::vector<std::string>> out;
  int section = -1;
  size_t pos = 0;
  while (pos < ini.size()) {
    size_t end = ini.find('\n', pos);
    if (end == std::string::npos) end = ini.size();
    std::string line = ini.substr(pos, end - pos);
    pos = end + 1;
    const size_t c = line.find("//");
    if (c != std::string::npos) line.resize(c);
    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
    size_t s = 0;
    while (s < line.size() && std::isspace(static_cast<unsigned char>(line[s]))) ++s;
    line.erase(0, s);
    if (line.empty()) continue;
    if (line[0] == '[') {
      const size_t close = line.find(']');
      section = close == std::string::npos ? -1 : std::atoi(line.substr(1, close - 1).c_str());
      continue;
    }
    const size_t eq = line.find('=');
    if (section < 0 || eq == std::string::npos) continue;
    std::string key = line.substr(0, eq), value = line.substr(eq + 1);
    for (char& ch : key) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (key.find("sound") != std::string::npos || key.find("frame") != std::string::npos ||
        key.find("scale") != std::string::npos || value.size() != 7)
      continue;
    if (!std::all_of(value.begin(), value.end(), [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) != 0; }))
      continue;
    std::string code = value.substr(4, 3);
    for (char& ch : code) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    auto& v = out[section];
    if (std::find(v.begin(), v.end(), code) == v.end()) v.push_back(code);
  }
  for (auto& [id, v] : out) std::sort(v.begin(), v.end());
  return out;
}

// The HD frame cache's size in MB: what the ini asks for ([hires] cache_mb), but never so much that the card has less than
// kVramReserveMb left for the engine, the areas and the driver (vram_mb 0 = the driver did not say: the ini's number).
constexpr int kVramReserveMb = 1536, kMinCacheMb = 256;
inline int CacheBudgetMb(int ini_mb, int vram_mb) {
  int mb = ini_mb > 0 ? ini_mb : 512;
  if (vram_mb > 0) mb = std::min(mb, std::max(kMinCacheMb, vram_mb - kVramReserveMb));
  return std::max(kMinCacheMb, mb);
}

// Preloads fill the cache only this far (percent): the rest is for what is drawn and was not preloaded.
constexpr int kPreloadSharePct = 85;

}  // namespace pstf::hires
