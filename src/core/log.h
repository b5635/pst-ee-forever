// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdio>

namespace pstf {

// Opens <game>/pst_forever/logs/pst_forever.log (truncated each start).
void LogOpen();
void Log(const char* fmt, ...);
FILE* LogFile();  // the open log, null before LogOpen (the Linux crash handler writes past stdio)

// <game>/pst_forever (no trailing slash), UTF-8.
const char* DataDir();

}  // namespace pstf
