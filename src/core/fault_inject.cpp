// SPDX-License-Identifier: GPL-2.0-or-later
// PSTF_FAULT: which guarded call is to fault (crashlog.h). The fault itself is in the crash log of each system.
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS  // sscanf with a bounded field
#endif
#include <cstdio>
#include <cstring>
#include <string>

#include "core/crashlog.h"
#include "core/log.h"
#include "platform/platform.h"

namespace pstf {

bool FaultWanted(const char* site, int index, uint64_t count) {
  static char want[32] = {};
  static int want_index = -1;
  static uint64_t want_count = 600;
  static int state = 0;  // 0 unread, 1 armed, 2 none / done
  if (state == 0) {
    state = 2;
    const std::string v = plat::EnvVar("PSTF_FAULT");
    if (!v.empty()) {
      unsigned long long c = 600;
      if (std::sscanf(v.c_str(), "%31[^:]:%d:%llu", want, &want_index, &c) >= 2) {
        want_count = c;
        state = 1;
        Log("crashlog: fault injection armed: %s handler %d at call %llu", want, want_index, c);
      }
    }
  }
  if (state != 1 || index != want_index || count < want_count || std::strcmp(site, want) != 0) return false;
  state = 2;
  Log("crashlog: injecting a fault into %s handler %d (call %llu)", site, index, static_cast<unsigned long long>(count));
  return true;
}

}  // namespace pstf
