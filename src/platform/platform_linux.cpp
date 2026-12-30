// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/platform.h"
#include "platform/files.h"

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

#include "core/ini.h"
#include "core/sha256.h"

// data/pst_forever.ini inside the library (Windows: a resource, src/core/defaults.rc). PSTF_INI_PATH from CMake.
__asm__(
    ".pushsection .rodata\n"
    ".hidden pstf_ini_begin\n.hidden pstf_ini_end\n"
    ".globl pstf_ini_begin\n.globl pstf_ini_end\n"
    "pstf_ini_begin:\n.incbin \"" PSTF_INI_PATH "\"\n"
    "pstf_ini_end:\n.byte 0\n"
    ".popsection\n");
extern "C" const char pstf_ini_begin[], pstf_ini_end[];

namespace pstf::plat {

const char kSep = '/';

std::string ExePath() {
  char path[4096];
  const ssize_t n = readlink("/proc/self/exe", path, sizeof path);
  return n > 0 ? std::string(path, static_cast<size_t>(n)) : std::string();
}
std::string ExeDir() {
  const std::string p = ExePath();
  return p.substr(0, p.find_last_of('/'));
}
void MakeDir(const std::string& dir) { mkdir(dir.c_str(), 0755); }
bool MoveOver(const std::string& from, const std::string& to) { return std::rename(from.c_str(), to.c_str()) == 0; }
bool CopyOver(const std::string& from, const std::string& to) {
  std::ifstream in(from, std::ios::binary);
  std::ofstream out(to, std::ios::binary | std::ios::trunc);
  if (!in || !out) return false;
  out << in.rdbuf();
  return static_cast<bool>(out.flush());
}
FILE* OpenLogFile(const std::string& path, bool append) { return std::fopen(path.c_str(), append ? "ae" : "we"); }  // e: not handed to child processes
FILE* OpenBinary(const std::string& path) { return std::fopen(path.c_str(), "wbe"); }

FILE* OpenRead(const std::filesystem::path& path) { return std::fopen(Local(path).c_str(), "rbe"); }
std::filesystem::path GameDir() { return std::filesystem::path(ExePath()).parent_path(); }
int CompareNoCase(const char* a, const char* b) { return strcasecmp(a, b); }
int CompareNoCase(const char* a, const char* b, size_t n) { return strncasecmp(a, b, n); }

std::string EmbeddedIni() { return std::string(pstf_ini_begin, pstf_ini_end); }

std::string ExeSha256() {
  std::ifstream f("/proc/self/exe", std::ios::binary);
  if (!f) return "";
  Sha256 h;
  std::vector<char> buf(1 << 20);
  while (f.read(buf.data(), static_cast<std::streamsize>(buf.size())) || f.gcount() > 0)
    h.Add(buf.data(), static_cast<size_t>(f.gcount()));
  return h.Hex();
}
const char* WrongExeNote() { return ""; }

ClockTime LocalClock() {
  timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  tm t;
  localtime_r(&ts.tv_sec, &t);
  return {t.tm_hour, t.tm_min, t.tm_sec, static_cast<int>(ts.tv_nsec / 1000000)};
}
double NowMs() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<double>(ts.tv_sec) * 1000.0 + static_cast<double>(ts.tv_nsec) / 1e6;
}
bool StartSampler(const std::string&, double) { return false; }
void StopSampler() {}
uint64_t TickMs() { return static_cast<uint64_t>(NowMs()); }
bool PreciseWaits() { return true; }
bool WaitPrecise(double ms) {
  if (ms <= 0) return true;
  timespec left{static_cast<time_t>(ms / 1000.0), static_cast<long>(std::fmod(ms, 1000.0) * 1e6)};
  while (nanosleep(&left, &left) != 0 && errno == EINTR) {
  }
  return true;
}
std::string EnvVar(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}
long LastInputAgeMs() { return -1; }  // X11 and Wayland each have their own way; only a hint in the dev log

void ThreadLow() { setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 5); }  // of this thread only; no way back up
bool ThreadBackground(bool) { return false; }

std::shared_ptr<void> OpenShared(const std::filesystem::path& path, uint64_t* size) {
  const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  struct stat st;
  if (fd < 0) return nullptr;
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
    close(fd);
    return nullptr;
  }
  *size = static_cast<uint64_t>(st.st_size);
  return std::shared_ptr<void>(new int(fd), [](void* p) {
    close(*static_cast<int*>(p));
    delete static_cast<int*>(p);
  });
}
bool ReadShared(void* file, uint64_t at, void* out, size_t n) {
  auto* to = static_cast<char*>(out);
  while (n) {
    const ssize_t got = pread(*static_cast<int*>(file), to, n, static_cast<off_t>(at));
    if (got < 0 && errno == EINTR) continue;
    if (got <= 0) return false;
    to += got, at += static_cast<uint64_t>(got), n -= static_cast<size_t>(got);
  }
  return true;
}
std::vector<uint8_t> ReadWhole(const std::filesystem::path& path, size_t max) {
  uint64_t size = 0;
  const auto f = OpenShared(path, &size);
  if (!f || !size || size >= max) return {};
  std::vector<uint8_t> v(size);
  if (!ReadShared(f.get(), 0, v.data(), v.size())) v.clear();
  return v;
}

std::string ProfileGet(const std::string& file, const char* section, const char* key) {
  std::ifstream f(file, std::ios::binary);
  return ProfileLineGet(std::string(std::istreambuf_iterator<char>(f), {}), section, key);
}
bool ProfileSet(const std::string& file, const char* section, const char* key, const std::string& value) {
  std::ifstream in(file, std::ios::binary);
  const std::string text = ProfileLineSet(std::string(std::istreambuf_iterator<char>(in), {}), section, key, value);
  in.close();
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out << text;
  return static_cast<bool>(out.flush());
}
bool StartOptionsWindow() {
  const std::string dir = ExeDir(), tool = dir + "/pst_forever_config";
  if (access(tool.c_str(), X_OK) != 0) return false;
  // Two forks: the window is nobody's child, so the game has nothing to wait for. No LD_PRELOAD in it.
  const pid_t p = fork();
  if (p == 0) {
    if (fork() == 0) {
      unsetenv("LD_PRELOAD");
      if (chdir(dir.c_str()) == 0) execl(tool.c_str(), tool.c_str(), static_cast<char*>(nullptr));
    }
    _exit(0);
  }
  if (p > 0) waitpid(p, nullptr, 0);
  return p > 0;
}
int RunOptionsWindowAndWait(const char* arg) {
  const std::string dir = ExeDir(), tool = dir + "/pst_forever_config";
  if (access(tool.c_str(), X_OK) != 0) return -1;
  const pid_t p = fork();
  if (p == 0) {  // no LD_PRELOAD in it: the window is not the game
    unsetenv("LD_PRELOAD");
    if (chdir(dir.c_str()) == 0) execl(tool.c_str(), tool.c_str(), arg, static_cast<char*>(nullptr));
    _exit(127);
  }
  if (p < 0) return -1;
  int status = 0;
  while (waitpid(p, &status, 0) < 0 && errno == EINTR) {
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
std::filesystem::path UserDir(const std::string& engine_name) {
  // As the engine looks for it (SDL_GetPrefPath): $XDG_DATA_HOME, else ~/.local/share.
  if (const char* x = std::getenv("XDG_DATA_HOME"); x && *x) return std::filesystem::path(x) / engine_name;
  const char* h = std::getenv("HOME");
  return h && *h ? std::filesystem::path(h) / ".local/share" / engine_name : std::filesystem::path();
}

namespace {
// Protection of the mapping that holds `addr`, -1 = not mapped.
int ProtAt(uint64_t addr) {
  std::ifstream maps("/proc/self/maps");
  std::string line;
  while (std::getline(maps, line)) {
    unsigned long long lo = 0, hi = 0;
    char p[5] = {};
    if (std::sscanf(line.c_str(), "%llx-%llx %4s", &lo, &hi, p) != 3 || addr < lo || addr >= hi) continue;
    return (p[0] == 'r' ? PROT_READ : 0) | (p[1] == 'w' ? PROT_WRITE : 0) | (p[2] == 'x' ? PROT_EXEC : 0);
  }
  return -1;
}
}  // namespace

bool WriteProtected(void* dst, const void* src, size_t n) {
  if (!n) return true;
  const uint64_t page = static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
  const uint64_t a = reinterpret_cast<uint64_t>(dst), last = (a + n - 1) & ~(page - 1);
  // Page by page: a write over the end of a mapping puts each page's own protection back.
  std::vector<int> old;
  for (uint64_t p = a & ~(page - 1); p <= last; p += page) {
    old.push_back(ProtAt(p));
    if (old.back() < 0) return false;
  }
  uint64_t p = a & ~(page - 1);
  for (size_t i = 0; i < old.size(); ++i, p += page)
    if (mprotect(reinterpret_cast<void*>(p), page, old[i] | PROT_READ | PROT_WRITE) != 0) {
      while (i-- > 0) mprotect(reinterpret_cast<void*>(p -= page), page, old[i]);
      return false;
    }
  std::memcpy(dst, src, n);
  p = a & ~(page - 1);
  for (int prot : old) mprotect(reinterpret_cast<void*>(p), page, prot), p += page;
  __builtin___clear_cache(static_cast<char*>(dst), static_cast<char*>(dst) + n);
  return true;
}

uint8_t* AllocExecNear(uint64_t base, size_t n) {
  for (uint64_t a = (base & ~0xFFFFull) - 0x10000; a > base - 0x70000000ull; a -= 0x10000) {
    void* want = reinterpret_cast<void*>(a);
    void* p = mmap(want, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == want) return static_cast<uint8_t*>(p);
    if (p != MAP_FAILED) munmap(p, n);  // a kernel before 4.17 takes the address as a hint only
  }
  return nullptr;
}

bool InGameImage(uint64_t addr, bool code) {
  struct Ask {
    uint64_t addr;
    bool code, hit;
  } ask{addr, code, false};
  // The first object of the list is the program itself.
  dl_iterate_phdr(
      [](dl_phdr_info* info, size_t, void* out) {
        auto* a = static_cast<Ask*>(out);
        for (int i = 0; i < info->dlpi_phnum; ++i) {
          const auto& h = info->dlpi_phdr[i];
          const uint64_t lo = info->dlpi_addr + h.p_vaddr;
          if (h.p_type == PT_LOAD && a->addr >= lo && a->addr < lo + h.p_memsz) a->hit = ((h.p_flags & PF_X) != 0) == a->code;
        }
        return 1;
      },
      &ask);
  return ask.hit;
}
namespace {
size_t PageSize() { return static_cast<size_t>(sysconf(_SC_PAGESIZE)); }
size_t WholePages(size_t bytes) { return (bytes + PageSize() - 1) / PageSize() * PageSize(); }
}  // namespace
void* AllocBeforeGuard(size_t bytes) {
  const size_t n = WholePages(bytes);
  void* block = mmap(nullptr, n + PageSize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (block == MAP_FAILED) return nullptr;
  mprotect(static_cast<uint8_t*>(block) + n, PageSize(), PROT_NONE);
  return static_cast<uint8_t*>(block) + n - bytes;
}
void* AllocAfterGuard(size_t bytes) {
  void* block = mmap(nullptr, PageSize() + WholePages(bytes), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (block == MAP_FAILED) return nullptr;
  mprotect(block, PageSize(), PROT_NONE);
  return static_cast<uint8_t*>(block) + PageSize();
}
void FreeBeforeGuard(void* p, size_t bytes) {
  munmap(static_cast<uint8_t*>(p) + bytes - WholePages(bytes), WholePages(bytes) + PageSize());
}

std::string ModuleAt(uint64_t addr, uint64_t* base) {
  Dl_info info{};
  if (!dladdr(reinterpret_cast<const void*>(addr), &info) || !info.dli_fname) {
    if (base) *base = 0;
    return "";
  }
  if (base) *base = reinterpret_cast<uint64_t>(info.dli_fbase);
  const char* name = std::strrchr(info.dli_fname, '/');
  return name ? name + 1 : info.dli_fname;
}

void* GlProc(const char* name) {
  if (void* p = dlsym(RTLD_DEFAULT, name)) return p;  // Torment links libGL.so.1
  using GetFn = void* (*)(const char*);
  auto get = reinterpret_cast<GetFn>(dlsym(RTLD_DEFAULT, "glXGetProcAddressARB"));
  return get ? get(name) : nullptr;
}
bool GlContextCurrent() {
  // SDL makes the context with GLX (X11) or EGL (Wayland).
  using CtxFn = void* (*)();
  for (const char* n : {"glXGetCurrentContext", "eglGetCurrentContext"})
    if (auto ctx = reinterpret_cast<CtxFn>(dlsym(RTLD_DEFAULT, n)))
      if (ctx()) return true;
  return false;
}
void* AlProc(const char* name) { return dlsym(RTLD_DEFAULT, name); }  // Torment links libopenal.so.1
bool LoadOpenAl(const std::wstring&, std::vector<Import>* out, std::string* why) {
  out->clear();
  if (AlProc("alcIsExtensionPresent")) return true;
  *why = "the game has no OpenAL loaded";
  return false;
}
namespace {
// The program's own slot for a function of a shared library: its relocation of that name (.got.plt with `call f@plt`, .got with
// -fno-plt). Before the first call a lazy slot still leads to the linker, so the function itself comes from dlsym.
uint64_t ProgramSlot(const char* name) {
  struct Find {
    const char* name;
    uint64_t slot;
  } find{name, 0};
  dl_iterate_phdr(
      [](dl_phdr_info* info, size_t, void* p) {
        auto* f = static_cast<Find*>(p);
        const ElfW(Dyn)* dyn = nullptr;
        for (int i = 0; i < info->dlpi_phnum; ++i)
          if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) dyn = reinterpret_cast<const ElfW(Dyn)*>(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
        const ElfW(Sym)* symbols = nullptr;
        const char* strings = nullptr;
        const ElfW(Rela) *plt = nullptr, *other = nullptr;
        size_t plt_bytes = 0, other_bytes = 0;
        // the loader has already turned these addresses into real ones
        for (; dyn && dyn->d_tag != DT_NULL; ++dyn) {
          if (dyn->d_tag == DT_SYMTAB) symbols = reinterpret_cast<const ElfW(Sym)*>(dyn->d_un.d_ptr);
          if (dyn->d_tag == DT_STRTAB) strings = reinterpret_cast<const char*>(dyn->d_un.d_ptr);
          if (dyn->d_tag == DT_JMPREL) plt = reinterpret_cast<const ElfW(Rela)*>(dyn->d_un.d_ptr);
          if (dyn->d_tag == DT_PLTRELSZ) plt_bytes = dyn->d_un.d_val;
          if (dyn->d_tag == DT_RELA) other = reinterpret_cast<const ElfW(Rela)*>(dyn->d_un.d_ptr);
          if (dyn->d_tag == DT_RELASZ) other_bytes = dyn->d_un.d_val;
        }
        const std::pair<const ElfW(Rela)*, size_t> tables[] = {{plt, plt_bytes}, {other, other_bytes}};
        for (const auto& [rela, bytes] : tables)
          for (size_t i = 0; symbols && strings && rela && i < bytes / sizeof *rela; ++i) {
            const auto type = ELF64_R_TYPE(rela[i].r_info);
            if (type != R_X86_64_JUMP_SLOT && type != R_X86_64_GLOB_DAT) continue;
            if (std::strcmp(strings + symbols[ELF64_R_SYM(rela[i].r_info)].st_name, f->name) != 0) continue;
            f->slot = info->dlpi_addr + rela[i].r_offset;
            return 1;
          }
        return 1;  // the first object of the list is the program itself
      },
      &find);
  return find.slot;
}
}  // namespace
bool FindOpenAlImport(const char* name, Import* out) {
  const uint64_t slot = ProgramSlot(name);
  void* function = AlProc(name);
  if (!slot || !function) return false;
  *out = {slot, function};
  return true;
}
bool BeforeExit(void (*)(), Import*) { return false; }

ProcessUse Usage() {
  ProcessUse u;
  std::ifstream st("/proc/self/statm");
  unsigned long long size = 0, resident = 0, shared = 0;
  if (st >> size >> resident >> shared) {
    const double mb = static_cast<double>(sysconf(_SC_PAGESIZE)) / 1048576.0;
    u.private_mb = static_cast<double>(resident - std::min(resident, shared)) * mb;
    u.working_mb = static_cast<double>(resident) * mb;
  }
  if (DIR* d = opendir("/proc/self/fd")) {
    while (dirent* e = readdir(d)) u.handles += e->d_name[0] != '.';
    closedir(d);
    if (u.handles) --u.handles;  // the one opendir itself holds
  }
  return u;
}

}  // namespace pstf::plat
