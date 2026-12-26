// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/version_guard.h"

#include "core/log.h"
#include "engine/symbols.h"
#include "platform/platform.h"

namespace pstf {

bool IsSupportedExe() {
  const std::string got = plat::ExeSha256();
  if (got != sym::kExeSha256) {
    Log("version guard: %s sha256 %s is not the supported 3.2.2.0 build%s; nothing installed",
        sym::kExeName, got.c_str(), plat::WrongExeNote());
    return false;
  }
  return true;
}

}  // namespace pstf
