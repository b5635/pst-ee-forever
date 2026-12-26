// SPDX-License-Identifier: GPL-2.0-or-later
// core/sysmem.h on Linux: /proc and the graphics card's own numbers. OpenGL tells a card's memory (preload_logic.h asks
// NVX/ATI meminfo); a card that is part of the processor is known by its driver's name.
#include "core/sysmem.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

namespace pstf::sysmem {
namespace {
int KbLine(const char* file, const char* name) {  // "Name:   123 kB" -> MB
  std::ifstream f(file);
  std::string line;
  const size_t n = std::strlen(name);
  while (std::getline(f, line))
    if (line.compare(0, n, name) == 0) return static_cast<int>(std::strtoll(line.c_str() + n, nullptr, 10) / 1024);
  return 0;
}
}  // namespace

Ram ReadRam() {
  Ram r;
  r.free_mb = KbLine("/proc/meminfo", "MemAvailable:");
  r.total_mb = KbLine("/proc/meminfo", "MemTotal:");
  r.private_mb = KbLine("/proc/self/status", "RssAnon:") + KbLine("/proc/self/status", "VmSwap:");
  r.peak_mb = KbLine("/proc/self/status", "VmHWM:");
  return r;
}

Gpu ReadGpu(const std::string& gl_renderer) {
  Gpu g;
  g.name = gl_renderer;
  g.found = !gl_renderer.empty();
  // Mesa's names: "Mesa Intel(R) UHD Graphics 620", "AMD Radeon Graphics (radeonsi, renoir, ..)", "llvmpipe (..)".
  for (const char* s : {"Intel(R) UHD", "Intel(R) HD", "Intel(R) Iris", "Radeon Graphics (", "Radeon(TM) Graphics", "Vega 8", "Vega 7",
                        "Custom GPU 0405", "VANGOGH", "llvmpipe", "softpipe"})
    if (gl_renderer.find(s) != std::string::npos) g.integrated = true;
  return g;
}

std::string RamText(const Ram& r) {
  char b[120];
  std::snprintf(b, sizeof b, "RAM free %d of %d MB, game %d MB (peak %d)", r.free_mb, r.total_mb, r.private_mb, r.peak_mb);
  return b;
}

}  // namespace pstf::sysmem
