// SPDX-License-Identifier: GPL-2.0-or-later
// GuardedCall and the crash log on Linux. What ends the process runs in a child.
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>
#include <thread>

#include "core/crashlog.h"
#include "core/log.h"
#include "linux/fake_game.h"
#include "mini_test.h"

using namespace pstf;

namespace {
int g_ran = 0;
void Fine(uint64_t v) { g_ran += static_cast<int>(v); }
void BadRead(uint64_t v) { g_ran += *reinterpret_cast<volatile int*>(v); }
void Illegal(uint64_t) { __builtin_trap(); }
void Nested(uint64_t) {
  uint32_t code = 0;
  if (!GuardedCall(&BadRead, 8, &code) && code == SIGSEGV) g_ran += 100;
  GuardedCall(&Fine, 1);
  BadRead(16);  // the outer guard must be in force again
}
size_t Count(const std::string& s, const std::string& what) {
  size_t n = 0;
  for (size_t p = s.find(what); p != std::string::npos; p = s.find(what, p + 1)) ++n;
  return n;
}
}  // namespace

TEST_CASE("linux: a guarded fault comes back, as often as it happens") {
  InstallCrashLog();
  uint32_t code = 0;
  g_ran = 0;
  CHECK(GuardedCall(&Fine, 5, &code) && g_ran == 5 && code == 0);
  CHECK(!GuardedCall(&BadRead, 0, &code) && code == SIGSEGV);
  CHECK(!GuardedCall(&BadRead, 0, &code) && code == SIGSEGV);  // the signal is not left blocked
  CHECK(!GuardedCall(&Illegal, 0, &code) && code == SIGILL);
  CHECK(!GuardedCall(&Nested, 0, &code) && code == SIGSEGV && g_ran == 106);
  const std::string log = fake::LogText();
  CHECK(log.find("CRASH (first chance) SIGSEGV at pstf_linux_tests+") != std::string::npos);
  CHECK(log.find(", read\n  address 0\n") != std::string::npos);
  CHECK(log.find("  stack +") != std::string::npos);
}

TEST_CASE("linux: a test's own fault is not logged as a crash") {
  const size_t before = Count(fake::LogText(), "CRASH (");
  uint32_t code = 0;
  CHECK(!GuardedCall(&InjectedFault, 0, &code) && code == SIGSEGV);
  CHECK(Count(fake::LogText(), "CRASH (") == before);
  CHECK(fake::LogText().find("injected fault (PSTF_FAULT) SIGSEGV") != std::string::npos);
}

TEST_CASE("linux: PSTF_FAULT names one call") {
  setenv("PSTF_FAULT", "tick:3:20", 1);
  CHECK(!FaultWanted("tick", 3, 19));
  CHECK(!FaultWanted("tick", 2, 20));
  CHECK(!FaultWanted("pre", 3, 20));
  CHECK(FaultWanted("tick", 3, 20));
  CHECK(!FaultWanted("tick", 3, 21));  // once
  unsetenv("PSTF_FAULT");
}

TEST_CASE("linux: an unguarded fault still ends the process, on any thread") {
  for (int threaded = 0; threaded < 2; ++threaded) {
    std::fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
      alarm(20);  // a handler that hangs must not hang the test
      if (threaded) std::thread([] { BadRead(0); }).join();
      BadRead(0);
      _exit(0);
    }
    int status = 0;
    CHECK(waitpid(child, &status, 0) == child);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV);
  }
}
