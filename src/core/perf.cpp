// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/perf.h"

#include <windows.h>

#include <cstdio>

#include "core/log.h"
#include "core/perf_logic.h"
#include "engine/lua.h"
#include "modules/dev/lua_bridge.h"

namespace pstf::perf {
namespace {
Frames g_frames;
Costs g_costs;
double g_last_start = 0.0, g_ours_worst = 0.0, g_engine_ms = 0.0;
uint64_t g_logged = 0;
double g_log_window = 0.0;  // start of the current minute of hitch lines
int g_log_in_window = 0;
std::string g_last;
constexpr int kLinesPerMinute = 30;

void Describe(double ms, uint64_t frame, std::string* out) {
  char b[256];
  const double ours = g_costs.Total();
  std::snprintf(b, sizeof b, "hitch %.1f ms at iteration %llu (typical %.1f ms), engine frame %.1f ms, ours %.1f ms", ms,
                static_cast<unsigned long long>(frame), g_frames.Median(), g_engine_ms, ours);
  *out = b;
  Costs::Row rows[8];
  const int n = g_costs.Sorted(rows, 8);
  for (int i = 0; i < n; ++i) {
    if (rows[i].ms < 0.5 && i > 0) break;
    std::snprintf(b, sizeof b, "%s %s %.1f (%d)", i ? "," : ":", rows[i].what, rows[i].ms, rows[i].count);
    *out += b;
  }
  if (ours < 0.5 * ms) *out += ms - g_engine_ms > 0.5 * ms ? "; the rest is outside the engine frame (frame pacing, swap, the OS)"
                                                         : "; the rest is the engine or the driver";
}
}  // namespace

double NowMs() {
  static LARGE_INTEGER f{};
  if (!f.QuadPart) QueryPerformanceFrequency(&f);
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return double(c.QuadPart) * 1000.0 / double(f.QuadPart);
}

void Add(const char* what, double ms) { g_costs.Add(what, ms); }
void EngineFrame(double ms) { g_engine_ms = ms; }

void IterationStart(uint64_t frame) {
  const double now = NowMs();
  if (g_last_start > 0.0) {
    const double ms = now - g_last_start;
    const double ours = g_costs.Total();
    const bool hitch = g_frames.Add(ms);
    if (hitch) {
      if (ours > g_ours_worst) g_ours_worst = ours;
      Describe(ms, frame, &g_last);
      if (now - g_log_window > 60000.0) {
        if (g_log_in_window > kLinesPerMinute)
          Log("perf: %d more hitches in the last minute were not logged", g_log_in_window - kLinesPerMinute);
        g_log_window = now;
        g_log_in_window = 0;
      }
      if (++g_log_in_window <= kLinesPerMinute) {
        Log("perf: %s", g_last.c_str());
        ++g_logged;
      }
    }
  }
  g_costs.Clear();
  g_last_start = now;
}

std::string Summary() {
  char b[200];
  std::snprintf(b, sizeof b, "frames=%llu hitches=%llu worst=%.1f median=%.1f p99=%d p999=%d ours_worst=%.1f last=",
                static_cast<unsigned long long>(g_frames.frames()), static_cast<unsigned long long>(g_frames.hitches()),
                g_frames.worst(), g_frames.Median(), g_frames.Quantile(0.99), g_frames.Quantile(0.999), g_ours_worst);
  return b + g_last;
}

void Reset() {
  g_frames = Frames();
  g_ours_worst = 0.0;
  g_last.clear();
}

namespace {
// PSTF_Perf([reset]) -> Summary(); reset = 1 starts the counts over after the answer.
int __cdecl LuaPerf(engine::LuaState* L) {
  const int reset = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  const std::string s = Summary();
  Log("lua: PSTF_Perf -> %s", s.c_str());
  if (reset) Reset();
  engine::LuaPushString(L, s.c_str());
  return 1;
}
}  // namespace

void InstallProbe() { dev::AddLuaFunction("PSTF_Perf", &LuaPerf); }

}  // namespace pstf::perf
