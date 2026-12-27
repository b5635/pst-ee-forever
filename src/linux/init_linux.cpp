// SPDX-License-Identifier: GPL-2.0-or-later
// Core entry on Linux (Windows: core/init.cpp), called from linux/entry.cpp before the game's own code runs.
#include "linux/init_linux.h"

#include "core/config.h"
#include "core/crashlog.h"
#include "core/log.h"
#include "core/modules.h"
#include "core/version_guard.h"

namespace pstf {

void Start() {
  LogOpen();
  Log("pst_forever for Linux " PSTF_VERSION ", " __DATE__ " " __TIME__);
  InstallCrashLog();
  if (!IsSupportedExe()) return;
  LogOtherModules();
  AskStartChoice();
  InstallModules(Config());
  Log("linux: ready");
}

}  // namespace pstf
