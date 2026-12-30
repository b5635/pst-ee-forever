// SPDX-License-Identifier: GPL-2.0-or-later
// Where the game thread is, every half millisecond (env PSTF_SAMPLE=1 while PSTF_PerfRecord runs): a thread of ours stops it for a few
// microseconds, copies its instruction pointer and the top of its stack, and lets it go on. The line has the time and every value
// that points behind a call in Torment.exe (E+rva) or pst_forever.dll (D+rva), innermost first; `tools/frames.py --samples` names them.
// Nothing is allocated, locked or written while the thread is stopped.
#include <windows.h>

#include <psapi.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>

#include "platform/platform.h"

namespace pstf::plat {
namespace {
std::atomic<bool> g_run{false};
std::thread* g_thread = nullptr;  // new, never destroyed (DLL unload)
HANDLE g_target = nullptr;
ULONG_PTR g_stack_low = 0, g_stack_high = 0;
constexpr size_t kStack = 24 * 1024;
struct Range {
  uint64_t lo, hi;
  char tag;
} g_code[2];

bool AfterCall(uint64_t va) {
  const uint8_t* p = reinterpret_cast<const uint8_t*>(va);
  if (p[-5] == 0xE8) return true;
  for (int n = 2; n <= 7; ++n)  // call [mem] / call reg
    if (p[-n] == 0xFF && ((p[-n + 1] >> 3) & 7) == 2) return true;
  return false;
}

Range CodeOf(HMODULE m, char tag) {
  MODULEINFO i{};
  GetModuleInformation(GetCurrentProcess(), m, &i, sizeof i);
  const uint64_t base = reinterpret_cast<uint64_t>(m);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
  const auto* s = IMAGE_FIRST_SECTION(nt);  // .text comes first in both
  return {base + s->VirtualAddress + 16, base + s->VirtualAddress + s->Misc.VirtualSize, tag};
}

void Work(FILE* f, double t0) {
  alignas(16) static uint8_t copy[kStack];
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  while (g_run) {
    LARGE_INTEGER due;
    due.QuadPart = -5000;  // 0.5 ms
    if (timer && SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0)) WaitForSingleObject(timer, 50);
    else Sleep(1);
    CONTEXT c;
    c.ContextFlags = CONTEXT_CONTROL;
    if (SuspendThread(g_target) == DWORD(-1)) break;
    size_t n = 0;
    const bool ok = GetThreadContext(g_target, &c) != 0;
    if (ok && c.Rsp >= g_stack_low && c.Rsp < g_stack_high) {
      n = g_stack_high - c.Rsp < kStack ? size_t(g_stack_high - c.Rsp) : kStack;
      std::memcpy(copy, reinterpret_cast<const void*>(c.Rsp), n);
    }
    ResumeThread(g_target);
    if (!ok) continue;
    std::fprintf(f, "%.2f", NowMs() - t0);
    auto put = [&](uint64_t va, bool top) {
      for (const Range& r : g_code)
        if (va >= r.lo && va < r.hi && (top || AfterCall(va))) {
          std::fprintf(f, " %c%llX", r.tag, static_cast<unsigned long long>(va - (r.lo - 16) + 0x1000));
          return true;
        }
      return false;
    };
    if (!put(c.Rip, true)) std::fputs(" ?", f);  // the system, the C library or the graphics driver
    int got = 0;
    for (size_t i = 0; i + 8 <= n && got < 48; i += 8) {
      uint64_t v;
      std::memcpy(&v, copy + i, 8);
      got += put(v, false) ? 1 : 0;
    }
    std::fputc('\n', f);
  }
  if (timer) CloseHandle(timer);
  std::fclose(f);
}
}  // namespace

bool StartSampler(const std::string& path, double t0) {
  StopSampler();
  FILE* f = OpenLogFile(path);
  if (!f) return false;
  HMODULE own = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&StartSampler), &own);
  g_code[0] = CodeOf(GetModuleHandleW(nullptr), 'E');
  g_code[1] = CodeOf(own, 'D');
  GetCurrentThreadStackLimits(&g_stack_low, &g_stack_high);
  if (!g_target && !DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_target, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
    std::fclose(f);
    return false;
  }
  g_run = true;
  g_thread = new std::thread(Work, f, t0);
  return true;
}

void StopSampler() {
  if (!g_thread) return;
  g_run = false;
  g_thread->join();
  delete g_thread;
  g_thread = nullptr;
}

}  // namespace pstf::plat
