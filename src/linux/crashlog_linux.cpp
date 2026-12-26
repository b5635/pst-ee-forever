// SPDX-License-Identifier: GPL-2.0-or-later
// The Linux half of core/crashlog.h: signals instead of structured exceptions. A fault inside GuardedCall jumps back
// to it, any other one is logged and handed on to whoever handled it before us (nobody: the usual core dump).
//
// The handler may run while the thread holds a lock of the C library, so it takes none: it writes to the log's file
// descriptor and reads /proc/self/maps itself.
#include "core/crashlog.h"

#include <fcntl.h>
#include <link.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/log.h"
#include "platform/platform.h"

namespace pstf {
namespace {

constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
struct sigaction g_old[NSIG];
std::atomic<int> g_logged{0};
std::atomic<bool> g_injecting{false};  // set by InjectedFault: the next fault is the test's own (PSTF_FAULT)

// initial-exec: reading it in the handler must not make the loader allocate thread storage.
__attribute__((tls_model("initial-exec"))) thread_local sigjmp_buf* t_guard = nullptr;

void Raw(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void Raw(const char* fmt, ...) {
  FILE* f = LogFile();
  if (!f) return;
  char b[512];
  va_list ap;
  va_start(ap, fmt);
  const int n = std::vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  if (n > 0 && write(fileno(f), b, static_cast<size_t>(n) < sizeof b ? static_cast<size_t>(n) : sizeof b - 1) < 0) return;
}

struct Mapping {
  uint64_t lo = 0, hi = 0, base = 0;  // base: where the file it belongs to starts
  bool read = false, exec = false;
  char name[64] = {};
};

// The mapping that holds `addr`, from /proc/self/maps, a line at a time.
bool FindMapping(uint64_t addr, Mapping* out) {
  const int fd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  char line[512], buf[4096], file[256] = {};
  size_t len = 0;
  uint64_t file_base = 0;
  bool found = false;
  ssize_t got;
  while (!found && (got = read(fd, buf, sizeof buf)) > 0) {
    for (ssize_t i = 0; i < got && !found; ++i) {
      if (buf[i] != '\n') {
        if (len < sizeof line - 1) line[len++] = buf[i];
        continue;
      }
      line[len] = 0;
      len = 0;
      char* p = line;
      const uint64_t lo = strtoull(p, &p, 16), hi = strtoull(p + 1, &p, 16);
      const char* path = std::strchr(p, '/');
      if (!path) {
        file[0] = 0;
      } else if (std::strncmp(path, file, sizeof file - 1) != 0) {
        std::snprintf(file, sizeof file, "%s", path);
        file_base = lo;
      }
      if (addr < lo || addr >= hi) continue;
      found = true;
      *out = {};
      out->lo = lo, out->hi = hi, out->base = path ? file_base : 0;
      out->read = p[1] == 'r', out->exec = p[3] == 'x';
      const char* name = path ? std::strrchr(path, '/') + 1 : "";
      std::snprintf(out->name, sizeof out->name, "%.*s", static_cast<int>(sizeof out->name - 1), name);
    }
  }
  close(fd);
  return found;
}

// "Torment+3B6D20" style.
void Where(uint64_t va, char* out, size_t n) {
  Mapping m;
  if (FindMapping(va, &m) && m.name[0])
    std::snprintf(out, n, "%s+%llX", m.name, static_cast<unsigned long long>(va - m.base));
  else
    std::snprintf(out, n, "%llX", static_cast<unsigned long long>(va));
}

const char* SignalName(int sig) {
  switch (sig) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS: return "SIGBUS";
    case SIGILL: return "SIGILL";
    case SIGFPE: return "SIGFPE";
    case SIGABRT: return "SIGABRT";
    default: return "signal";
  }
}

void LogCrash(int sig, const siginfo_t* info, const ucontext_t* uc) {
  const greg_t* r = uc->uc_mcontext.gregs;
  auto reg = [&](int i) { return static_cast<unsigned long long>(r[i]); };
  char at[160];
  Where(reg(REG_RIP), at, sizeof at);
  const bool memory = sig == SIGSEGV || sig == SIGBUS;
  Raw("CRASH (first chance) %s at %s, thread %ld%s\n", SignalName(sig), at, syscall(SYS_gettid),
      !memory ? "" : (r[REG_ERR] & 16) ? ", execute" : (r[REG_ERR] & 2) ? ", write" : ", read");
  if (memory) Raw("  address %llX\n", static_cast<unsigned long long>(reinterpret_cast<uint64_t>(info->si_addr)));
  Raw("  rax=%llX rbx=%llX rcx=%llX rdx=%llX rsi=%llX rdi=%llX\n", reg(REG_RAX), reg(REG_RBX), reg(REG_RCX), reg(REG_RDX),
      reg(REG_RSI), reg(REG_RDI));
  Raw("  rsp=%llX rbp=%llX r8=%llX r9=%llX r12=%llX r13=%llX r14=%llX r15=%llX\n", reg(REG_RSP), reg(REG_RBP), reg(REG_R8),
      reg(REG_R9), reg(REG_R12), reg(REG_R13), reg(REG_R14), reg(REG_R15));
  // Stack scan: code pointers above rsp (callers, in order; a few stale values too).
  Mapping stack;
  if (!FindMapping(reg(REG_RSP), &stack) || !stack.read) return;
  const uint64_t* sp = reinterpret_cast<const uint64_t*>(reg(REG_RSP) & ~7ull);
  int shown = 0;
  for (const uint64_t* p = sp; reinterpret_cast<uint64_t>(p + 1) <= stack.hi && p < sp + 1024 && shown < 24; ++p) {
    if (*p < 0x10000 || *p > 0x00007FFFFFFFFFFFull) continue;
    Mapping m;
    if (!FindMapping(*p, &m) || !m.exec || !m.name[0]) continue;
    Raw("  stack +%03llX %s+%llX\n", static_cast<unsigned long long>((p - sp) * 8), m.name,
        static_cast<unsigned long long>(*p - m.base));
    ++shown;
  }
}

void Handler(int sig, siginfo_t* info, void* ctx) {
  const int saved_errno = errno;
  if (g_injecting.exchange(false)) {
    // Not a crash: a test's deliberate fault. A distinct line, so a script that stops at "CRASH (" runs on.
    Raw("injected fault (PSTF_FAULT) %s on thread %ld: the GuardedCall around it must catch it\n", SignalName(sig),
        syscall(SYS_gettid));
  } else if (g_logged.fetch_add(1) < 8) {
    LogCrash(sig, info, static_cast<const ucontext_t*>(ctx));
  }
  if (t_guard && sig != SIGABRT) siglongjmp(*t_guard, sig);
  errno = saved_errno;
  const struct sigaction& old = g_old[sig];
  if ((old.sa_flags & SA_SIGINFO) && old.sa_sigaction) return old.sa_sigaction(sig, info, ctx);
  if (!(old.sa_flags & SA_SIGINFO) && old.sa_handler != SIG_DFL && old.sa_handler != SIG_IGN) return old.sa_handler(sig);
  // The default action: back in place, and the faulting instruction runs again. A signal somebody sent is sent again.
  struct sigaction dfl = {};
  dfl.sa_handler = SIG_DFL;
  sigaction(sig, &dfl, nullptr);
  if (info->si_code <= 0) raise(sig);
}

}  // namespace

void InstallCrashLog() {
  static bool done = false;
  if (done) return;
  done = true;
  struct sigaction sa = {};
  sa.sa_sigaction = &Handler;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigemptyset(&sa.sa_mask);
  bool ok = true;
  for (int sig : kSignals) ok = sigaction(sig, &sa, &g_old[sig]) == 0 && ok;
  Log(ok ? "crashlog: installed" : "crashlog: not every signal could be watched");
}

void InjectedFault(uint64_t) {
  g_injecting = true;
  *reinterpret_cast<volatile int*>(static_cast<uintptr_t>(0)) = 1;
}

// noinline: sigsetjmp's frame must stay this function's own.
__attribute__((noinline)) bool GuardedCall(void (*fn)(uint64_t), uint64_t arg, uint32_t* code) {
  sigjmp_buf here;
  sigjmp_buf* const outer = t_guard;
  const int sig = sigsetjmp(here, 1);
  if (sig != 0) {
    t_guard = outer;
    if (code) *code = static_cast<uint32_t>(sig);
    return false;
  }
  t_guard = &here;
  fn(arg);
  t_guard = outer;
  return true;
}

void LogOtherModules() {
  std::string others;
  dl_iterate_phdr(
      [](dl_phdr_info* info, size_t, void* out) {
        const std::string f = info->dlpi_name ? info->dlpi_name : "";
        if (f.empty() || f[0] != '/' || f.compare(0, 5, "/usr/") == 0 || f.compare(0, 4, "/lib") == 0) return 0;
        if (f.size() >= 17 && f.compare(f.size() - 17, 17, "libpst_forever.so") == 0) return 0;
        std::string* o = static_cast<std::string*>(out);
        *o += (o->empty() ? "" : ", ") + f;
        return 0;
      },
      &others);
  Log("other libraries loaded: %s", others.empty() ? "none" : others.c_str());
}

}  // namespace pstf
