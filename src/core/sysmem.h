// SPDX-License-Identifier: GPL-2.0-or-later
// What memory this PC has: physical RAM free/installed, this process's own use, and the graphics adapter the game
// renders on (DXGI: its name, own memory, the OS budget for it, integrated or not). Windows only; the rules that use
// it are pure (modules/hires/preload_logic.h ChooseCacheMb).
#pragma once
#include <string>

namespace pstf::sysmem {

struct Ram {
  int free_mb = 0, total_mb = 0;     // physical
  int private_mb = 0, peak_mb = 0;   // this process: committed now, highest committed so far
};
Ram ReadRam();

struct Gpu {
  bool found = false;       // a DXGI adapter matched the GL renderer (or the first hardware one was taken)
  bool matched = false;     // by name
  std::string name;
  int dedicated_mb = 0;     // DXGI_ADAPTER_DESC1 DedicatedVideoMemory
  int shared_mb = 0;        // SharedSystemMemory
  int budget_mb = 0;        // QueryVideoMemoryInfo local budget (0 = not offered)
  int used_mb = 0;          // ... local usage of this process
  bool integrated = false;  // dedicated < kSharedGpuBelowMb
};
// `gl_renderer` = glGetString(GL_RENDERER). Cheap enough for a probe (a DXGI factory each call).
Gpu ReadGpu(const std::string& gl_renderer);

// Running under Wine (a Mac through CrossOver/Whisky, Linux, Steam Deck): ntdll exports wine_get_version. `version`
// gets its answer ("9.0"), empty on Windows.
bool UnderWine(std::string* version = nullptr);

// "RAM free F of T MB, game P MB (peak K)" for log lines.
std::string RamText(const Ram& r);

}  // namespace pstf::sysmem
