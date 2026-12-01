// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/version_guard.h"

#include <windows.h>

#include "core/install_check.h"
#include "core/log.h"
#include "engine/symbols.h"

namespace pstf {

bool IsSupportedExe() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  const std::string got = Sha256File(path);
  if (got != sym::kExeSha256) {
    Log("version guard: Torment.exe sha256 %s is not the supported 3.2.2.0 build%s; nothing installed",
        got.c_str(), PeMachine(path) == kPeMachineX86 ? " (it is the 32-bit build)" : "");
    return false;
  }
  return true;
}

}  // namespace pstf
