// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/perf.h"

#include <cstdio>

#include "core/log.h"
#include "core/perf_logic.h"
#include "engine/frame.h"
#include "engine/lua.h"
#include "modules/dev/lua_bridge.h"
#include "platform/platform.h"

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

FILE* g_rec = nullptr;
double g_rec_t0 = 0.0, g_rec_flushed = 0.0;
bool g_tick = false;  // the iteration being timed ran the world update

// One recorded iteration: start, length, engine frame, ours, world tick, then every cost as name=ms.
void Row(double start, double ms, double ours) {
  std::fprintf(g_rec, "%.2f,%.3f,%.3f,%.3f,%d,\"", start - g_rec_t0, ms, g_engine_ms, ours, g_tick ? 1 : 0);
  Costs::Row rows[Costs::kMax];
  const int n = g_costs.Sorted(rows, Costs::kMax);
  for (int i = 0; i < n && rows[i].ms >= 0.02; ++i) std::fprintf(g_rec, "%s%s=%.2f", i ? ";" : "", rows[i].what, rows[i].ms);
  std::fputs("\"\n", g_rec);  // quoted: names hold commas
  if (start - g_rec_flushed > 2000.0) {  // a game closed from outside loses two seconds at most
    g_rec_flushed = start;
    std::fflush(g_rec);
  }
}

// The frame rate goes into the log once a minute, so a player's log answers "how smooth was it".
Frames g_minute;
double g_minute_start = 0.0;
void Minute(double now, double ms) {
  if (g_minute_start == 0.0) g_minute_start = now;
  g_minute.Add(ms);
  if (now - g_minute_start < 60000.0) return;
  Log("perf: last minute: %.0f fps, slowest 1%% %.0f fps, longest frame %.1f ms, %llu hitches", g_minute.AverageFps(),
      g_minute.LowFps(), g_minute.worst(), static_cast<unsigned long long>(g_minute.hitches()));
  g_minute = Frames();
  g_minute_start = now;
}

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

double NowMs() { return plat::NowMs(); }

void Add(const char* what, double ms) { g_costs.Add(what, ms); }
void EngineFrame(double ms) {
  g_engine_ms = ms;
  g_tick = engine::InterpTickFrame();
}

bool Record(const std::string& label) {
  if (g_rec) std::fclose(g_rec);
  g_rec = nullptr;
  plat::StopSampler();
  if (label.empty()) return true;
  std::string name;
  for (const char c : label) name += (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : '_';
  const std::string logs = std::string(DataDir()) + plat::kSep + "logs" + plat::kSep;
  g_rec = plat::OpenLogFile(logs + "frames_" + name + ".csv");
  if (!g_rec) return false;
  std::fputs("t_ms,ms,engine_ms,ours_ms,tick,costs\n", g_rec);
  g_rec_t0 = g_rec_flushed = NowMs();
  static const bool sample = plat::EnvVar("PSTF_SAMPLE").rfind("1", 0) == 0;
  if (sample) plat::StartSampler(logs + "samples_" + name + ".txt", g_rec_t0);
  return true;
}

void IterationStart(uint64_t frame) {
  const double now = NowMs();
  if (g_last_start > 0.0) {
    const double ms = now - g_last_start;
    const double ours = g_costs.Total();
    const bool hitch = g_frames.Add(ms);
    Minute(now, ms);
    if (g_rec) Row(g_last_start, ms, ours);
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

// PSTF_PerfRecord(label) -> 1 when logs/frames_<label>.csv is open; no label stops.
int __cdecl LuaPerfRecord(engine::LuaState* L) {
  const std::string label = engine::LuaStringArg(L, 1);
  const bool ok = Record(label);
  Log("lua: PSTF_PerfRecord(%s) -> %d", label.c_str(), ok ? 1 : 0);
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}
}  // namespace

void InstallProbe() {
  dev::AddLuaFunction("PSTF_Perf", &LuaPerf);
  dev::AddLuaFunction("PSTF_PerfRecord", &LuaPerfRecord);
}

}  // namespace pstf::perf
