// SPDX-License-Identifier: GPL-2.0-or-later
// platform_linux.cpp, and the core that stands on it (log, config).
#include <sys/mman.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "core/config.h"
#include "core/log.h"
#include "linux/fake_game.h"
#include "mini_test.h"
#include "platform/platform.h"

using namespace pstf;

namespace {
std::string ReadFile(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
std::string Prot(const void* p) {
  std::ifstream maps("/proc/self/maps");
  std::string line;
  while (std::getline(maps, line)) {
    unsigned long long lo = 0, hi = 0;
    char prot[5] = "";
    if (std::sscanf(line.c_str(), "%llx-%llx %4s", &lo, &hi, prot) == 3 && reinterpret_cast<uint64_t>(p) >= lo &&
        reinterpret_cast<uint64_t>(p) < hi)
      return prot;
  }
  return "";
}
}  // namespace

TEST_CASE("linux: the program's own path") {
  const std::string exe = plat::ExePath();
  CHECK(exe.size() > 17 && exe.substr(exe.size() - 17) == "/pstf_linux_tests");
  CHECK(plat::ExeDir() + "/pstf_linux_tests" == exe);
  CHECK(std::string(DataDir()) == plat::ExeDir() + "/pst_forever");
  CHECK(plat::ExeSha256().size() == 64);
}

TEST_CASE("linux: the shipped ini is inside the library") {
  CHECK(plat::EmbeddedIni() == ReadFile(PSTF_SOURCE_DIR "/data/pst_forever.ini"));
  CHECK(EmbeddedIni().find("[voice]") != std::string::npos);
}

TEST_CASE("linux: files") {
  const std::string a = plat::ExeDir() + "/pf_test_a", b = plat::ExeDir() + "/pf_test_b";
  FILE* f = plat::OpenBinary(a);
  CHECK(f != nullptr);
  if (!f) return;
  std::fwrite("x\n\0y", 1, 4, f);
  std::fclose(f);
  CHECK(ReadFile(a) == std::string("x\n\0y", 4));
  CHECK(plat::CopyOver(a, b) && ReadFile(b).size() == 4 && ReadFile(a).size() == 4);
  std::ofstream(a) << "new";
  CHECK(plat::MoveOver(a, b) && ReadFile(b) == "new" && !std::ifstream(a));
  CHECK(!plat::MoveOver(a, b) && ReadFile(b) == "new");
  std::remove(b.c_str());
}

TEST_CASE("linux: clock, environment, process") {
  const double t0 = plat::NowMs();
  usleep(20000);
  const double ms = plat::NowMs() - t0;
  CHECK(ms >= 19.0 && ms < 5000.0);
  CHECK(plat::TickMs() >= static_cast<uint64_t>(t0));
  setenv("PSTF_TEST_VAR", "a b", 1);
  CHECK(plat::EnvVar("PSTF_TEST_VAR") == "a b");
  unsetenv("PSTF_TEST_VAR");
  CHECK(plat::EnvVar("PSTF_TEST_VAR").empty());
  const plat::ClockTime c = plat::LocalClock();
  CHECK(c.hour >= 0 && c.hour < 24 && c.minute < 60 && c.second <= 60 && c.ms < 1000);
  const plat::ProcessUse u = plat::Usage();
  CHECK(u.working_mb > 0.5 && u.private_mb > 0 && u.private_mb <= u.working_mb && u.handles >= 3);
}

TEST_CASE("linux: writing over protected memory keeps the protection") {
  const size_t page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
  auto* m = static_cast<uint8_t*>(mmap(nullptr, 3 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  CHECK(m != MAP_FAILED);
  mprotect(m, page, PROT_READ | PROT_EXEC);
  mprotect(m + page, page, PROT_READ);
  const uint8_t v[] = {1, 2, 3, 4};
  CHECK(plat::WriteProtected(m + page - 2, v, 4));  // over the edge of two pages with their own protection
  CHECK(std::memcmp(m + page - 2, v, 4) == 0);
  CHECK(Prot(m) == "r-xp");
  CHECK(Prot(m + page) == "r--p");
  munmap(m + 2 * page, page);
  CHECK(!plat::WriteProtected(m + 2 * page, v, 4));      // nothing there
  CHECK(!plat::WriteProtected(m + 2 * page - 2, v, 4));  // half of it
  CHECK(m[2 * page - 2] == 0);
  munmap(m, 2 * page);
}

TEST_CASE("linux: code memory within reach of a call") {
  const uint64_t base = reinterpret_cast<uint64_t>(&ReadFile);
  uint8_t* a = plat::AllocExecNear(base, 0x1000);
  uint8_t* b = plat::AllocExecNear(base, 0x1000);
  CHECK(a && b && a != b);
  for (uint8_t* p : {a, b}) CHECK(reinterpret_cast<uint64_t>(p) < base && base - reinterpret_cast<uint64_t>(p) < 0x7FFF0000ull);
  if (a) {
    CHECK(Prot(a) == "rwxp");
    a[0] = 0xB8, a[1] = 7, a[2] = a[3] = a[4] = 0, a[5] = 0xC3;  // mov eax, 7; ret
    CHECK(reinterpret_cast<int (*)()>(a)() == 7);
  }
}

TEST_CASE("linux: whose address is it") {
  uint64_t base = 1;
  CHECK(plat::ModuleAt(reinterpret_cast<uint64_t>(&plat::ExePath), &base) == "pstf_linux_tests" && base != 0);
  CHECK(plat::ModuleAt(reinterpret_cast<uint64_t>(&std::getenv), &base).find("libc.so") == 0 ||
        plat::ModuleAt(reinterpret_cast<uint64_t>(&std::getenv), &base) == "pstf_linux_tests");  // a PLT entry
  CHECK(plat::ModuleAt(16, &base).empty() && base == 0);
  CHECK(plat::GlProc("glNoSuchFunction") == nullptr);
  CHECK(!plat::GlContextCurrent());
}

TEST_CASE("linux: a first start writes the ini and a log") {
  std::remove((plat::ExeDir() + "/pst_forever/pst_forever.ini").c_str());
  LogOpen();
  Log("hello %d", 42);
  const std::string line = fake::LogText();
  CHECK(line.size() >= 22 && line[2] == ':' && line[12] == ' ' && line.find("hello 42\n") == 13);
  const IniMap& ini = Config();
  CHECK(IniBool(ini, "voice.examine", false));
  const std::string path = std::string(DataDir()) + "/pst_forever.ini";
  CHECK(!ReadFile(path).empty());
  CHECK(SaveConfigValue("voice.cut", "0"));
  CHECK(!IniBool(ConfigOnDisk(), "voice.cut", true));
  CHECK(IniBool(ConfigOnDisk(), "voice.examine", false));  // the rest as it was
  CHECK(!std::ifstream(path + ".tmp"));
}
