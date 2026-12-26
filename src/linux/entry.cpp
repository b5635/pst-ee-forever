// SPDX-License-Identifier: GPL-2.0-or-later
// How the library gets into the game: pst_forever.sh starts it with LD_PRELOAD (the version.dll loader's job on
// Windows). Our __libc_start_main then stands in front of the C library's: it runs once every library is loaded and
// set up, ours included, and before a line of the game's own code.
//
// LD_PRELOAD is handed on to every program the game starts, and a shell or a launcher may carry it too: in anything
// that is not called Torment nothing happens at all.
#include <dlfcn.h>

#include <cstdlib>
#include <string>

#include "linux/init_linux.h"
#include "platform/platform.h"

#define PSTF_EXPORT __attribute__((visibility("default")))

using MainFn = int (*)(int, char**, char**);
using StartFn = int (*)(MainFn, int, char**, MainFn, void (*)(), void (*)(), void*);

extern "C" PSTF_EXPORT int __libc_start_main(MainFn main, int argc, char** argv, MainFn init, void (*fini)(),
                                             void (*rtld_fini)(), void* stack_end) {
  const std::string exe = pstf::plat::ExePath();
  if (exe.size() >= 8 && exe.compare(exe.size() - 8, 8, "/Torment") == 0) pstf::Start();
  const auto real = reinterpret_cast<StartFn>(dlsym(RTLD_NEXT, "__libc_start_main"));
  if (!real) std::abort();
  return real(main, argc, argv, init, fini, rtld_fini, stack_end);
}
