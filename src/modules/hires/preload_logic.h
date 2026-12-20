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

// What the machine has, read when GL is first up (core/sysmem.*). 0 = not known.
struct MemFacts {
  int ram_free_mb = 0, ram_total_mb = 0;  // physical memory free / installed
  int gpu_mb = 0;       // the graphics card's own memory: the OS budget for it (DXGI), else what the driver says
  bool shared = false;  // integrated graphics: the GPU takes its memory out of the same RAM
};

// The HD frame cache's size in MB. [hires] cache_mb 0 = Auto (the default): sized to what this PC has. Any other
// number is used as the player set it.
// Auto, from measurements (2026-12-20, every HD pack on, Hive save, NVIDIA): the game's RAM was ~2.7 GB + 1.1 x the
// cache (the GL driver keeps a copy of each texture in the process), and a 6 GB cache under a 7 GB process limit
// closed the game during the effects preload (a 16 GB laptop with integrated graphics, Nexus 2026-12-18). So:
// - RAM: what is free now less kRamReserveMb (the rest of the game, other mods' files, Windows and other programs),
//   divided by what each cache MB costs in RAM: 1.5 with a graphics card, 2.5 with integrated graphics (the
//   texture's GPU copy lives in the same RAM);
// - a graphics card keeps kVramReserveMb of its own memory for the engine, the HD areas and the driver;
// - at most kAutoMaxCacheMb (the old default: more gave no fewer disk reads), at least kMinCacheMb, whole 256 MB.
constexpr int kVramReserveMb = 1536, kMinCacheMb = 256, kRamReserveMb = 4096, kAutoMaxCacheMb = 6144, kRamUnknownMb = 1024;
struct CacheChoice {
  int mb;
  bool automatic;
  const char* why;  // what set the size
};
inline CacheChoice ChooseCacheMb(int ini_mb, const MemFacts& m) {
  if (ini_mb > 0) return {ini_mb, false, "the ini's number"};
  int mb = kAutoMaxCacheMb;
  const char* why = "the largest auto size";
  if (m.ram_free_mb <= 0) {
    mb = kRamUnknownMb, why = "free RAM unknown";
  } else {
    const int room = (m.ram_free_mb - kRamReserveMb) * 2 / (m.shared ? 5 : 3);
    if (room < mb) mb = room, why = m.shared ? "free RAM (integrated graphics)" : "free RAM";
  }
  if (!m.shared && m.gpu_mb > 0 && m.gpu_mb - kVramReserveMb < mb) mb = m.gpu_mb - kVramReserveMb, why = "the graphics card's memory";
  mb = std::max(kMinCacheMb, mb / 256 * 256);
  return {mb, true, why};
}
// The GL renderer string's DXGI adapter: "NVIDIA GeForce RTX 4060 Ti/PCIe/SSE2" is "NVIDIA GeForce RTX 4060 Ti".
// The longest adapter name the renderer starts with (case ignored); -1 = none.
inline int MatchAdapter(const std::string& gl_renderer, const std::vector<std::string>& names) {
  auto lower = [](std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
  };
  const std::string gl = lower(gl_renderer);
  int best = -1;
  size_t best_len = 0;
  for (size_t i = 0; i < names.size(); ++i) {
    std::string n = lower(names[i]);
    while (!n.empty() && n.back() == ' ') n.pop_back();
    if (!n.empty() && gl.compare(0, n.size(), n) == 0 && n.size() > best_len) best = int(i), best_len = n.size();
  }
  return best;
}
// Integrated graphics: the adapter has (almost) no memory of its own (Intel 128 MB, AMD APUs 512 MB).
constexpr int kSharedGpuBelowMb = 1024;

// Preloads fill the cache only this far (percent): the rest is for what is drawn and was not preloaded.
constexpr int kPreloadSharePct = 85;

}  // namespace pstf::hires
