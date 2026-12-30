// SPDX-License-Identifier: GPL-2.0-or-later
// What the mod's core needs from the operating system. One header, two implementations: platform_win.cpp and
// platform_linux.cpp. Shared code (core, engine adapters, modules) calls these instead of Win32 or POSIX, so it builds
// for both games as it is. Only what the shared code uses: grow it when a module is ported (docs/LINUX_PORT.md).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "platform/abi.h"

namespace pstf::plat {

// --- files ---
extern const char kSep;               // '\\' or '/'
std::string ExePath();                // the running game binary
std::string ExeDir();                 // its folder, no trailing separator
void MakeDir(const std::string& dir);  // one level; fine if it exists
bool MoveOver(const std::string& from, const std::string& to);  // rename, replacing `to`
bool CopyOver(const std::string& from, const std::string& to);
FILE* OpenLogFile(const std::string& path, bool append = false);  // others may read it while the game runs
// Where the calling thread is, every 0.5 ms, into path (profiling; sampler_win.cpp). False on Linux: use perf there.
bool StartSampler(const std::string& path, double t0);
void StopSampler();
FILE* OpenBinary(const std::string& path);   // for writing, truncated
FILE* OpenRead(const std::filesystem::path& path);  // binary, for reading; null if missing
std::filesystem::path GameDir();      // ExeDir() as a path: any letter the file system allows
std::string EmbeddedIni();            // data/pst_forever.ini as built into this library, "" if missing
std::string ExeSha256();              // lower-case hex of the game binary on disk, "" unreadable
const char* WrongExeNote();           // more about an unsupported binary, " (...)" or ""

int CompareNoCase(const char* a, const char* b);  // ASCII letters
int CompareNoCase(const char* a, const char* b, size_t n);

// --- clock, environment, input ---
struct ClockTime {
  int hour, minute, second, ms;
};
ClockTime LocalClock();
uint64_t TickMs();                    // milliseconds since some start, never goes back
inline uint32_t Ticks32() { return static_cast<uint32_t>(TickMs()); }  // its low half: differences only
double NowMs();                       // the same with fractions, for timing
// Waiting less than a scheduler tick without a busy loop. PreciseWaits: once, at install; false = the system has no
// such timer and WaitPrecise returns false without waiting.
bool PreciseWaits();
bool WaitPrecise(double ms);
std::string EnvVar(const char* name);  // "" if not set
#ifdef _WIN32
uint32_t DisplayHz();                 // refresh rate of the main display, 0 unknown
#endif
long LastInputAgeMs();                // since the last real key or mouse input on this machine, -1 unknown

bool KeyDown(int vk);                 // held now; vk = a Windows virtual-key code, as the ini has them
bool OurWindowFocused();
enum : int { kVkShift = 0x10, kVkControl = 0x11, kVkAlt = 0x12, kVkEnd = 0x23, kVkHome = 0x24, kVkF1 = 0x70 };

// --- threads ---
void ThreadLow();                     // this thread after the game's own
bool ThreadBackground(bool on);       // the disk too; false = the system has no such mode

// --- files read from several threads ---
std::shared_ptr<void> OpenShared(const std::filesystem::path& path, uint64_t* size);  // null = missing
bool ReadShared(void* file, uint64_t at, void* out, size_t n);
std::vector<uint8_t> ReadWhole(const std::filesystem::path& path, size_t max);  // empty = missing, empty or larger

// --- sound outside the engine ---
bool PlayWav(const std::filesystem::path& path);  // starts it and returns; a new one cuts the last

// --- small "[section] key=value" files (config_tool.ini) and other programs ---
std::string ProfileGet(const std::string& file, const char* section, const char* key);
bool ProfileSet(const std::string& file, const char* section, const char* key, const std::string& value);
bool StartOptionsWindow();            // pst_forever_config beside the game
// pst_forever_config beside the game with `arg` (one switch, e.g. "--start-choice"), waited for: its exit code, -1 = it
// could not start (missing). The game's own window does not exist yet when this runs (core/start_choice.h).
int RunOptionsWindowAndWait(const char* arg);
std::filesystem::path UserDir(const std::string& engine_name);  // where the game keeps saves and Baldur.lua, empty unknown

// --- code patching ---
bool WriteProtected(void* dst, const void* src, size_t n);  // writes over code or read-only data, protection put back
uint8_t* AllocExecNear(uint64_t base, size_t n);            // executable memory within rel32 reach below `base`
// Is `addr` in the game binary itself, in code (`code`) or in a part that is not code?
bool InGameImage(uint64_t addr, bool code);
// Test memory whose end touches a page no one may read: one byte too far faults. `bytes` long, null = none.
void* AllocBeforeGuard(size_t bytes);
void FreeBeforeGuard(void* p, size_t bytes);
// The same with that page in front: one byte before the start faults. Never freed (a probe's).
void* AllocAfterGuard(size_t bytes);
// The library or program an address belongs to ("" = none, allocated code) and where it is loaded.
std::string ModuleAt(uint64_t addr, uint64_t* base);

// --- libraries the game has loaded ---
void* GlProc(const char* name);  // an OpenGL function, null if missing
int GlWindowWidth();             // client width in pixels of the window the current GL context draws to, 0 unknown
bool GlContextCurrent();         // this thread has a GL context
// Where a finished frame can still be read once it is shown. Windows: the front buffer. Mesa keeps no front buffer a
// program can read (it comes back black); the back buffer still has the frame, or the one before it.
#ifdef _WIN32
constexpr unsigned kGlShownBuffer = 0x0404;  // GL_FRONT
#else
constexpr unsigned kGlShownBuffer = 0x0405;  // GL_BACK
#endif
void* AlProc(const char* name);  // an OpenAL function, null if missing
struct Import {
  uint64_t slot = 0;  // where the game keeps the function's address
  void* function = nullptr;
};
// Loads the OpenAL in `library` for the game and for AlProc: `out` = the game's imports with that library's functions, for the
// caller to write. False = `why`, nothing changed. Linux: the game's own library is the one, `out` stays empty.
bool LoadOpenAl(const std::wstring& library, std::vector<Import>* out, std::string* why);
// Where the game keeps the address of the OpenAL function `name`, and the function as it is now. For the caller to write a detour there.
bool FindOpenAlImport(const char* name, Import* out);
// `out` = the game's import of ExitProcess with one that runs `before` first, while every thread still runs; for the caller to
// write. False: the game does not import it. Linux: always false, exit() runs the libraries' clean-up with the threads alive.
bool BeforeExit(void (*before)(), Import* out);

struct ProcessUse {
  double private_mb = 0, working_mb = 0;
  unsigned long handles = 0, gdi = 0;  // open handles (Linux: file descriptors); GDI objects (Linux: 0)
};
ProcessUse Usage();

}  // namespace pstf::plat
