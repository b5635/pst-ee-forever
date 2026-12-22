// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/sysmem.h"

#include <windows.h>
#include <dxgi1_4.h>
#include <psapi.h>

#include <cstdio>
#include <vector>

#include "modules/hires/preload_logic.h"

namespace pstf::sysmem {

Ram ReadRam() {
  Ram r;
  MEMORYSTATUSEX ms{};
  ms.dwLength = sizeof ms;
  if (GlobalMemoryStatusEx(&ms)) {
    r.free_mb = int(ms.ullAvailPhys >> 20);
    r.total_mb = int(ms.ullTotalPhys >> 20);
  }
  PROCESS_MEMORY_COUNTERS_EX pc{};
  if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pc), sizeof pc)) {
    r.private_mb = int(pc.PrivateUsage >> 20);
    r.peak_mb = int(pc.PeakPagefileUsage >> 20);
  }
  return r;
}

bool UnderWine(std::string* version) {
  using VersionFn = const char*(__cdecl*)();
  static const HMODULE nt = GetModuleHandleW(L"ntdll.dll");
  static const auto fn = nt ? reinterpret_cast<VersionFn>(GetProcAddress(nt, "wine_get_version")) : nullptr;
  if (version) {
    const char* v = fn ? fn() : nullptr;
    *version = v ? v : "";
  }
  return fn != nullptr;
}

std::string RamText(const Ram& r) {
  char b[160];
  snprintf(b, sizeof b, "RAM free %d of %d MB, game %d MB (peak %d)", r.free_mb, r.total_mb, r.private_mb, r.peak_mb);
  return b;
}

Gpu ReadGpu(const std::string& gl_renderer) {
  Gpu g;
  // dxgi.dll is loaded by hand: no import for a DLL the proxy loader brings in early.
  static HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
  if (!dxgi) return g;
  using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
  const auto create = reinterpret_cast<CreateFactory>(GetProcAddress(dxgi, "CreateDXGIFactory1"));
  IDXGIFactory1* f = nullptr;
  if (!create || FAILED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&f))) || !f) return g;
  std::vector<IDXGIAdapter1*> adapters;
  std::vector<DXGI_ADAPTER_DESC1> descs;
  std::vector<std::string> names;
  IDXGIAdapter1* a = nullptr;
  for (UINT i = 0; f->EnumAdapters1(i, &a) != DXGI_ERROR_NOT_FOUND; ++i) {
    DXGI_ADAPTER_DESC1 d{};
    if (FAILED(a->GetDesc1(&d)) || (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
      a->Release();
      continue;
    }
    char n[256];
    WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, n, sizeof n, nullptr, nullptr);
    adapters.push_back(a);
    descs.push_back(d);
    names.push_back(n);
  }
  int pick = hires::MatchAdapter(gl_renderer, names);
  g.matched = pick >= 0;
  if (pick < 0 && !adapters.empty()) pick = 0;  // the first one is the system's default for GL too
  if (pick >= 0) {
    const DXGI_ADAPTER_DESC1& d = descs[size_t(pick)];
    g.found = true;
    g.name = names[size_t(pick)];
    g.dedicated_mb = int(d.DedicatedVideoMemory >> 20);
    g.shared_mb = int(d.SharedSystemMemory >> 20);
    g.integrated = g.dedicated_mb < hires::kSharedGpuBelowMb;
    IDXGIAdapter3* a3 = nullptr;
    if (SUCCEEDED(adapters[size_t(pick)]->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&a3))) && a3) {
      DXGI_QUERY_VIDEO_MEMORY_INFO info{};
      if (SUCCEEDED(a3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
        g.budget_mb = int(info.Budget >> 20);
        g.used_mb = int(info.CurrentUsage >> 20);
      }
      a3->Release();
    }
  }
  for (IDXGIAdapter1* x : adapters) x->Release();
  f->Release();
  return g;
}

}  // namespace pstf::sysmem
