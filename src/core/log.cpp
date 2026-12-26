// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/log.h"

#include <cstdarg>
#include <cstdio>
#include <string>

#include "platform/platform.h"

namespace pstf {
namespace {
FILE* g_log = nullptr;
std::string g_dir;
}  // namespace

const char* DataDir() {
  if (g_dir.empty()) g_dir = plat::ExeDir() + plat::kSep + "pst_forever";
  return g_dir.c_str();
}

void LogOpen() {
  const std::string dir = DataDir(), logs = dir + plat::kSep + "logs";
  plat::MakeDir(dir);
  plat::MakeDir(logs);
  g_log = plat::OpenLogFile(logs + plat::kSep + "pst_forever.log");
}

void Log(const char* fmt, ...) {
  if (!g_log) return;
  const plat::ClockTime t = plat::LocalClock();
  std::fprintf(g_log, "%02d:%02d:%02d.%03d ", t.hour, t.minute, t.second, t.ms);
  va_list ap;
  va_start(ap, fmt);
  std::vfprintf(g_log, fmt, ap);
  va_end(ap);
  std::fputc('\n', g_log);
  std::fflush(g_log);
}

FILE* LogFile() { return g_log; }

}  // namespace pstf
