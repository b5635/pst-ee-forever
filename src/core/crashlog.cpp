// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/crashlog.h"

#include <windows.h>
#include <psapi.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/install_check.h"
#include "core/log.h"

namespace pstf {
namespace {

volatile LONG g_logged = 0;

// "Torment.exe+3B6D20" style; no allocation (we may be in a bad state).
void Where(uint64_t va, char* out, size_t n) {
  HMODULE m = nullptr;
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCSTR>(va), &m) &&
      m) {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(m, path, MAX_PATH);
    const char* base = path;
    for (const char* p = path; *p; ++p)
      if (*p == '\\' || *p == '/') base = p + 1;
    std::snprintf(out, n, "%s+%llX", base, static_cast<unsigned long long>(va - reinterpret_cast<uint64_t>(m)));
  } else {
    std::snprintf(out, n, "%llX", static_cast<unsigned long long>(va));
  }
}

bool IsCode(uint64_t va) {
  MEMORY_BASIC_INFORMATION mi;
  if (va < 0x10000 || !VirtualQuery(reinterpret_cast<void*>(va), &mi, sizeof mi)) return false;
  return mi.State == MEM_COMMIT && mi.Type == MEM_IMAGE &&
         (mi.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE | PAGE_EXECUTE_READWRITE)) != 0;
}

bool Fatal(DWORD code) {
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
    case 0xC0000409:  // fast fail
      return true;
    default:
      return false;
  }
}

volatile LONG g_injecting = 0;  // set by InjectedFault: the next fault is the test's own (PSTF_FAULT)

LONG CALLBACK Handler(EXCEPTION_POINTERS* ep) {
  const EXCEPTION_RECORD* er = ep->ExceptionRecord;
  if (Fatal(er->ExceptionCode) && InterlockedExchange(&g_injecting, 0)) {
    // Not a crash: S179's deliberate fault. A distinct line, so launch.ps1 (which stops at "CRASH (") runs on and
    // the scenario can check that the feature turned itself off.
    Log("injected fault (PSTF_FAULT) %08lX on thread %lu: the GuardedCall around it must catch it",
        er->ExceptionCode, GetCurrentThreadId());
    return EXCEPTION_CONTINUE_SEARCH;
  }
  if (!Fatal(er->ExceptionCode) || InterlockedIncrement(&g_logged) > 8) return EXCEPTION_CONTINUE_SEARCH;
  const CONTEXT* c = ep->ContextRecord;
  char at[160];
  Where(reinterpret_cast<uint64_t>(er->ExceptionAddress), at, sizeof at);
  Log("CRASH (first chance) %08lX at %s, thread %lu%s", er->ExceptionCode, at, GetCurrentThreadId(),
      er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2
          ? (er->ExceptionInformation[0] == 1 ? ", write" : er->ExceptionInformation[0] == 8 ? ", execute" : ", read")
          : "");
  if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
    Log("  address %llX", static_cast<unsigned long long>(er->ExceptionInformation[1]));
  Log("  rax=%llX rbx=%llX rcx=%llX rdx=%llX rsi=%llX rdi=%llX", c->Rax, c->Rbx, c->Rcx, c->Rdx, c->Rsi, c->Rdi);
  Log("  rsp=%llX rbp=%llX r8=%llX r9=%llX r12=%llX r13=%llX r14=%llX r15=%llX", c->Rsp, c->Rbp, c->R8, c->R9,
      c->R12, c->R13, c->R14, c->R15);
  // Stack scan: code pointers above rsp (callers, in order; a few stale values too).
  const uint64_t* sp = reinterpret_cast<const uint64_t*>(c->Rsp);
  MEMORY_BASIC_INFORMATION mi;
  if (VirtualQuery(sp, &mi, sizeof mi) && mi.State == MEM_COMMIT) {
    const uint64_t end = reinterpret_cast<uint64_t>(mi.BaseAddress) + mi.RegionSize;
    int shown = 0;
    for (const uint64_t* p = sp; reinterpret_cast<uint64_t>(p + 1) <= end && p < sp + 1024 && shown < 24; ++p) {
      if (!IsCode(*p)) continue;
      Where(*p, at, sizeof at);
      Log("  stack +%03llX %s", static_cast<unsigned long long>((p - sp) * 8), at);
      ++shown;
    }
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void InstallCrashLog() {
  if (AddVectoredExceptionHandler(1, &Handler)) Log("crashlog: installed (engine dumps: Documents\\Infinity Engine - Enhanced Edition\\crash)");
}

bool FaultWanted(const char* site, int index, uint64_t count) {
  static char want[32] = {};
  static int want_index = -1;
  static uint64_t want_count = 600;
  static int state = 0;  // 0 unread, 1 armed, 2 none / done
  if (state == 0) {
    state = 2;
    char* v = nullptr;
    size_t n = 0;
    if (_dupenv_s(&v, &n, "PSTF_FAULT") == 0 && v) {
      unsigned long long c = 600;
      if (sscanf_s(v, "%31[^:]:%d:%llu", want, static_cast<unsigned>(sizeof want), &want_index, &c) >= 2) {
        want_count = c;
        state = 1;
        Log("crashlog: fault injection armed: %s handler %d at call %llu", want, want_index, c);
      }
      free(v);
    }
  }
  if (state != 1 || index != want_index || count < want_count || strcmp(site, want) != 0) return false;
  state = 2;
  Log("crashlog: injecting a fault into %s handler %d (call %llu)", site, index, static_cast<unsigned long long>(count));
  return true;
}

void InjectedFault(uint64_t) {
  InterlockedExchange(&g_injecting, 1);
  *reinterpret_cast<volatile int*>(static_cast<uintptr_t>(0)) = 1;
}

bool GuardedCall(void (*fn)(uint64_t), uint64_t arg, uint32_t* code) {
  __try {
    fn(arg);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    if (code) *code = GetExceptionCode();
    return false;
  }
}

void LogOtherModules() {
  HMODULE mods[512];
  DWORD got = 0;
  if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &got)) return;
  char win[MAX_PATH] = "", exe[MAX_PATH] = "";
  const size_t nw = GetWindowsDirectoryA(win, MAX_PATH);
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  const std::string self(exe), game = self.substr(0, self.find_last_of('\\') + 1);
  std::string others;
  for (DWORD i = 0; i < got / sizeof(HMODULE) && i < 512; ++i) {
    char f[MAX_PATH] = "";
    if (!GetModuleFileNameA(mods[i], f, MAX_PATH) || _strnicmp(f, win, nw) == 0 || _stricmp(f, exe) == 0) continue;
    const char* name = std::strrchr(f, '\\') ? std::strrchr(f, '\\') + 1 : f;
    if (_stricmp(name, "pst_forever.dll") == 0 || _stricmp(name, "version.dll") == 0) continue;
    others += (others.empty() ? "" : ", ") + std::string(name);
    if (_strnicmp(f, game.c_str(), game.size()) != 0) others += " (not in the game folder)";
  }
  std::string eeex = OtherLoaders(std::wstring(game.begin(), game.end() - 1));
  Log("other modules loaded: %s; EEex files in the game folder: %s", others.empty() ? "none" : others.c_str(),
      eeex.empty() ? "none" : eeex.c_str());
}

}  // namespace pstf
