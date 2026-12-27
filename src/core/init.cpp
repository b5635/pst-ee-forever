// SPDX-License-Identifier: GPL-2.0-or-later
// Core entry: called once by the version.dll loader on the main thread, before the CRT starts.
#include <windows.h>

#include "core/config.h"
#include "core/crashlog.h"
#include "core/log.h"
#include "core/modules.h"
#include "core/version_guard.h"

extern "C" __declspec(dllexport) int __cdecl PSTF_Init() {
  static bool done = false;
  if (done) return 0;
  done = true;
  pstf::LogOpen();
  pstf::Log("pst_forever " __DATE__ " " __TIME__);
  pstf::InstallCrashLog();
  if (!pstf::IsSupportedExe()) return 1;
  pstf::LogOtherModules();
  pstf::AskStartChoice();
  const auto& ini = pstf::Config();
  pstf::InstallModules(ini);
  return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(inst);
  return TRUE;
}
