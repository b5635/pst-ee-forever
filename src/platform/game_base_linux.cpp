// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/game_base.h"

#include <link.h>

namespace pstf::plat {

uint64_t GameBase() {
  uint64_t base = 0;
  // The first object of the list is the program itself.
  dl_iterate_phdr(
      [](dl_phdr_info* info, size_t, void* out) {
        *static_cast<uint64_t*>(out) = info->dlpi_addr;
        return 1;
      },
      &base);
  return base;
}

}  // namespace pstf::plat
