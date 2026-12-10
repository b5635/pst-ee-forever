// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/tick.h"

#include <vector>

#include "core/crashlog.h"
#include "core/log.h"
#include "core/patch.h"
#include "core/perf.h"
#include "engine/symbols.h"

namespace pstf {
namespace {
using SyncFn = void(__fastcall*)(void* chitin);
SyncFn g_sync = nullptr;
std::vector<TickFn> g_handlers;
std::vector<TickFn> g_on_fault;  // per handler, may be null
std::vector<const char*> g_names;  // per handler, for perf lines
uint64_t g_frame = 0;
int g_state = 0;  // 0 not tried, 1 installed, -1 failed

void __fastcall FrameTick(void* chitin) {
  perf::IterationStart(g_frame + 1);
  const double t0 = perf::NowMs();
  g_sync(chitin);
  perf::EngineFrame(perf::NowMs() - t0);
  ++g_frame;
  // By index, the handler copied out: a handler may add another one (PSTF_Input installs its own on first use), and
  // the push_back moves the vectors under a range-for (the test crash of 2026-12-10 in perf::Scope's name).
  for (size_t i = 0; i < g_handlers.size(); ++i) {
    const TickFn fn = g_handlers[i];
    if (!fn) continue;
    uint32_t code = 0;
    const int idx = static_cast<int>(i);
    perf::Scope timed(g_names[i]);
    if (!GuardedCall(FaultWanted("tick", idx, g_frame) ? &InjectedFault : fn, g_frame, &code)) {
      // A bug in a module must not take the game down: that module stops ticking.
      Log("tick: handler %d faulted (%08X) at frame %llu; it is turned off for this session", idx, code,
          static_cast<unsigned long long>(g_frame));
      g_handlers[i] = nullptr;
      if (TickFn undo = g_on_fault[idx]) {
        g_on_fault[idx] = nullptr;
        if (!GuardedCall(undo, g_frame, &code)) Log("tick: handler %d's fault cleanup faulted too (%08X)", idx, code);
      }
    }
  }
}

bool Install() {
  for (const auto& s : sym::kAll) {
    if (s.rva != sym::kRvaFrameTickCall) continue;
    const uint64_t original = RedirectCall(s, reinterpret_cast<void*>(&FrameTick));
    if (original != sym::kVaChitinSyncUpdate) {
      Log("tick: frame call site not patched (target %llX)", static_cast<unsigned long long>(original));
      return false;
    }
    g_sync = reinterpret_cast<SyncFn>(original);
    Log("tick: frame tick installed at %llX", static_cast<unsigned long long>(sym::kImageBase + s.rva));
    return true;
  }
  return false;
}
}  // namespace

bool AddTickHandler(TickFn fn, const char* name, TickFn on_fault) {
  if (g_state == 0) g_state = Install() ? 1 : -1;
  if (g_state < 0) return false;
  Log("tick: handler %zu = %s", g_handlers.size(), name);
  g_handlers.push_back(fn);
  g_on_fault.push_back(on_fault);
  g_names.push_back(name);
  return true;
}

}  // namespace pstf
