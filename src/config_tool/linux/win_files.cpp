// SPDX-License-Identifier: GPL-2.0-or-later
// include/windows.h: text, files, processes, resources and the command line.
#include <windows.h>

#include <dirent.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <clocale>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

#include "platform/files.h"
#include "platform/game_base.h"
#include "platform/platform.h"
#include "win_internal.h"

namespace fs = std::filesystem;
using pstf::plat::Local;
using pstf::wincompat::Utf8;
using pstf::wincompat::Wide;

namespace {
thread_local DWORD t_error = 0;
BOOL Done(bool ok) {
  if (!ok) t_error = static_cast<DWORD>(errno);
  return ok;
}
BOOL Done(const std::error_code& e) {
  if (e) t_error = static_cast<DWORD>(e.value());
  return !e;
}
std::string File(const wchar_t* p) { return Local(fs::path(Utf8(p))).string(); }
DWORD Put(const std::wstring& s, wchar_t* out, DWORD cap) {
  if (!cap) return static_cast<DWORD>(s.size() + 1);
  const size_t n = std::min<size_t>(s.size(), cap - 1);
  std::copy_n(s.begin(), n, out);
  out[n] = 0;
  return static_cast<DWORD>(n);
}
std::vector<std::wstring> g_args;
std::string g_ini;

struct Handle { virtual ~Handle() = default; };  // what a HANDLE points to
struct OpenFile : Handle {
  explicit OpenFile(FILE* f) : f(f) {}
  ~OpenFile() override { fclose(f); }
  FILE* f;
};
struct Find : Handle {  // the names found, handed out one by one
  std::string dir, pattern;
  std::vector<std::string> names;
  size_t at = 0;
};
Find& Names(HANDLE h) { return *static_cast<Find*>(static_cast<Handle*>(h)); }
HANDLE Give(Handle* h) { return h; }
bool FillFind(Find& f, WIN32_FIND_DATAW* out) {
  if (f.at >= f.names.size()) return false;
  const std::string& n = f.names[f.at++];
  struct stat st{};
  out->dwFileAttributes = lstat((f.dir + "/" + n).c_str(), &st) == 0 && S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
  Put(Wide(n), out->cFileName, 1024);
  return true;
}
// Starts a program that nobody waits for; false = there is no such program.
bool Run(const std::vector<std::string>& args, const char* dir = nullptr, pid_t* child = nullptr) {
  int p[2];
  if (pipe2(p, O_CLOEXEC) != 0) return false;
  const pid_t pid = fork();
  if (pid == 0) {
    if (!child && fork() != 0) _exit(0);
    std::vector<char*> a;
    for (const std::string& s : args) a.push_back(const_cast<char*>(s.c_str()));
    a.push_back(nullptr);
    if (!dir || chdir(dir) == 0) execvp(a[0], a.data());
    const char no = 1;
    [[maybe_unused]] const ssize_t w = write(p[1], &no, 1);
    _exit(127);
  }
  close(p[1]);
  char failed = 0;
  const bool ok = pid > 0 && read(p[0], &failed, 1) == 0;
  close(p[0]);
  if (pid > 0 && (!child || !ok)) waitpid(pid, nullptr, 0);
  if (child) *child = ok ? pid : 0;
  return ok;
}
}  // namespace

namespace pstf::wincompat {
std::string Utf8(const wchar_t* s, int n) {
  std::string out;
  for (int i = 0; n < 0 ? s[i] != 0 : i < n; ++i) {
    const uint32_t c = static_cast<uint32_t>(s[i]);
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) out += {static_cast<char>(0xC0 | c >> 6), static_cast<char>(0x80 | (c & 63))};
    else if (c < 0x10000) out += {static_cast<char>(0xE0 | c >> 12), static_cast<char>(0x80 | (c >> 6 & 63)), static_cast<char>(0x80 | (c & 63))};
    else out += {static_cast<char>(0xF0 | c >> 18), static_cast<char>(0x80 | (c >> 12 & 63)), static_cast<char>(0x80 | (c >> 6 & 63)), static_cast<char>(0x80 | (c & 63))};
  }
  return out;
}
std::wstring Wide(const std::string& s) {
  std::wstring out;
  for (size_t i = 0; i < s.size();) {
    const uint8_t c = static_cast<uint8_t>(s[i++]);
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    uint32_t v = c < 0x80 ? c : more == 3 ? c & 7 : more == 2 ? c & 15 : more == 1 ? c & 31 : 0xFFFD;
    for (; more > 0 && i < s.size() && (static_cast<uint8_t>(s[i]) & 0xC0) == 0x80; --more) v = v << 6 | (static_cast<uint8_t>(s[i++]) & 63);
    out += static_cast<wchar_t>(more ? 0xFFFD : v);
  }
  return out;
}
}  // namespace pstf::wincompat

int MultiByteToWideChar(UINT, DWORD, const char* s, int n, wchar_t* out, int cap) {
  const std::wstring w = Wide(n < 0 ? std::string(s) : std::string(s, static_cast<size_t>(n)));
  if (cap) std::copy_n(w.begin(), std::min<size_t>(w.size(), static_cast<size_t>(cap)), out);
  return static_cast<int>(w.size());
}
int WideCharToMultiByte(UINT, DWORD, const wchar_t* s, int n, char* out, int cap, const char*, BOOL*) {
  const std::string u = Utf8(s, n);
  if (cap) std::copy_n(u.begin(), std::min<size_t>(u.size(), static_cast<size_t>(cap)), out);
  return static_cast<int>(u.size());
}

// ---- files ----
DWORD GetFileAttributesW(const wchar_t* path) {
  struct stat st{};
  if (!Done(stat(File(path).c_str(), &st) == 0)) return INVALID_FILE_ATTRIBUTES;
  return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}
BOOL GetFileAttributesExW(const wchar_t* path, GET_FILEEX_INFO_LEVELS, WIN32_FILE_ATTRIBUTE_DATA* out) {
  struct stat st{};
  if (!Done(stat(File(path).c_str(), &st) == 0)) return FALSE;
  const uint64_t size = static_cast<uint64_t>(st.st_size), t = static_cast<uint64_t>(st.st_mtim.tv_sec) * 10000000u + static_cast<uint64_t>(st.st_mtim.tv_nsec) / 100;
  *out = {S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL, {static_cast<DWORD>(t), static_cast<DWORD>(t >> 32)},
          static_cast<DWORD>(size >> 32), static_cast<DWORD>(size)};
  return TRUE;
}
HANDLE FindFirstFileW(const wchar_t* pattern, WIN32_FIND_DATAW* out) {
  const fs::path p = File(pattern);
  auto* f = new Find;
  f->dir = p.parent_path().string(), f->pattern = p.filename().string();
  if (f->pattern == "*.*") f->pattern = "*";
  if (DIR* d = opendir(f->dir.c_str())) {
    while (const dirent* e = readdir(d))
      if (fnmatch(f->pattern.c_str(), e->d_name, FNM_CASEFOLD) == 0) f->names.push_back(e->d_name);
    closedir(d);
  }
  if (FillFind(*f, out)) return Give(f);
  delete f;
  return INVALID_HANDLE_VALUE;
}
BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW* out) { return FillFind(Names(h), out); }
BOOL FindClose(HANDLE h) { return CloseHandle(h); }
BOOL CreateDirectoryW(const wchar_t* path, void*) { return Done(mkdir(File(path).c_str(), 0755) == 0); }
BOOL RemoveDirectoryW(const wchar_t* path) { return Done(rmdir(File(path).c_str()) == 0); }
BOOL DeleteFileW(const wchar_t* path) { return Done(unlink(File(path).c_str()) == 0); }
BOOL CopyFileW(const wchar_t* from, const wchar_t* to, BOOL fail_if_exists) {
  // Beside the target first: a file that is in use (the library of a running game) keeps its old contents.
  std::error_code e;
  const std::string dst = File(to), tmp = dst + ".new";
  if (fail_if_exists && fs::exists(dst, e)) return FALSE;
  fs::copy_file(File(from), tmp, fs::copy_options::overwrite_existing, e);
  if (!e) fs::rename(tmp, dst, e);
  if (e) unlink(tmp.c_str());
  return Done(e);
}
BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD) { return Done(rename(File(from).c_str(), File(to).c_str()) == 0); }

HANDLE CreateFileW(const wchar_t* path, DWORD access, DWORD, void*, DWORD, DWORD, HANDLE) {
  FILE* f = fopen(File(path).c_str(), access & GENERIC_WRITE ? "wbe" : "rbe");
  Done(f != nullptr);
  return f ? Give(new OpenFile(f)) : INVALID_HANDLE_VALUE;
}
BOOL WriteFile(HANDLE f, const void* data, DWORD n, DWORD* wrote, void*) {
  FILE* to = static_cast<OpenFile*>(static_cast<Handle*>(f))->f;
  *wrote = static_cast<DWORD>(fwrite(data, 1, n, to));
  return Done(fflush(to) == 0 && *wrote == n);
}
BOOL CloseHandle(HANDLE h) {
  delete static_cast<Handle*>(h);
  return TRUE;
}

DWORD GetTempPathW(DWORD cap, wchar_t* out) {
  const std::string x = pstf::plat::EnvVar("XDG_CACHE_HOME"), home = pstf::plat::EnvVar("HOME");
  const std::string dir = !x.empty() ? x : home + "/.cache";
  std::error_code e;
  fs::create_directories(dir, e);
  return Put(Wide(dir + "/"), out, cap);
}
DWORD GetModuleFileNameW(HMODULE, wchar_t* out, DWORD cap) { return Put(Wide(pstf::plat::ExePath()), out, cap); }
DWORD GetPrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* fallback, wchar_t* out, DWORD cap, const wchar_t* file) {
  const std::string v = pstf::plat::ProfileGet(File(file), Utf8(section).c_str(), Utf8(key).c_str());
  return Put(v.empty() ? std::wstring(fallback) : Wide(v), out, cap);
}
BOOL WritePrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* value, const wchar_t* file) {
  return pstf::plat::ProfileSet(File(file), Utf8(section).c_str(), Utf8(key).c_str(), Utf8(value));
}

// ---- system ----
DWORD GetLastError() { return t_error; }
DWORD FormatMessageW(DWORD, const void*, DWORD error, DWORD, wchar_t* out, DWORD cap, void*) {
  return Put(Wide(std::error_code(static_cast<int>(error), std::generic_category()).message()), out, cap);
}
void GetLocalTime(SYSTEMTIME* t) {
  const time_t now = time(nullptr);
  tm l{};
  localtime_r(&now, &l);
  auto w = [](int v) { return static_cast<WORD>(v); };
  *t = {w(l.tm_year + 1900), w(l.tm_mon + 1), w(l.tm_wday), w(l.tm_mday), w(l.tm_hour), w(l.tm_min), w(l.tm_sec), 0};
}
void GetSystemTimeAsFileTime(FILETIME* t) {
  const uint64_t v = (static_cast<uint64_t>(time(nullptr)) + 11644473600ull) * 10000000ull;
  *t = {static_cast<DWORD>(v), static_cast<DWORD>(v >> 32)};
}
ULONGLONG GetTickCount64() { return pstf::plat::TickMs(); }
BOOL QueryPerformanceFrequency(LARGE_INTEGER* f) {
  f->QuadPart = 1000000000;
  return TRUE;
}
BOOL QueryPerformanceCounter(LARGE_INTEGER* c) {
  c->QuadPart = std::chrono::steady_clock::now().time_since_epoch() / std::chrono::nanoseconds(1);
  return TRUE;
}
void Sleep(DWORD ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
DWORD GetEnvironmentVariableA(const char* name, char* out, DWORD cap) {
  const char* v = getenv(name);
  if (!v) return 0;
  if (strlen(v) < cap) strcpy(out, v);
  return static_cast<DWORD>(strlen(v));
}
DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* out, DWORD cap) {
  const char* v = getenv(Utf8(name).c_str());
  return v ? Put(Wide(v), out, cap) : 0;
}
BOOL CreateProcessW(const wchar_t* exe, wchar_t* command, void*, void*, BOOL, DWORD, void*, const wchar_t*, STARTUPINFOW*, PROCESS_INFORMATION* pi) {
  std::vector<std::string> args;  // "one" two "three four"
  std::wstring cur;
  bool quoted = false, any = false;
  for (const wchar_t* p = command; ; ++p) {
    if (*p == L'"') quoted = !quoted, any = true;
    else if (*p == 0 || (*p == L' ' && !quoted)) {
      if (any) args.push_back(Utf8(cur.c_str()));
      cur.clear(), any = false;
      if (*p == 0) break;
    } else cur += *p, any = true;
  }
  if (args.empty()) return FALSE;
  args[0] = File(exe);
  *pi = {};
  return Run(args);
}
HANDLE CreateToolhelp32Snapshot(DWORD, DWORD) {
  DIR* d = opendir("/proc");
  if (!d) return INVALID_HANDLE_VALUE;
  auto* f = new Find;
  while (const dirent* e = readdir(d)) {
    char exe[4096];
    const ssize_t len = readlink(("/proc/" + std::string(e->d_name) + "/exe").c_str(), exe, sizeof exe);
    if (len > 0) f->names.push_back(fs::path(std::string(exe, static_cast<size_t>(len))).filename().string());
  }
  closedir(d);
  return Give(f);
}
BOOL Process32NextW(HANDLE h, PROCESSENTRY32W* out) {
  Find& f = Names(h);
  if (f.at >= f.names.size()) return FALSE;
  Put(Wide(f.names[f.at++]), out->szExeFile, 1024);
  return TRUE;
}
BOOL Process32FirstW(HANDLE h, PROCESSENTRY32W* out) { return Process32NextW(h, out); }
HRESULT SHGetKnownFolderPath(const KNOWNFOLDERID&, DWORD, HANDLE, PWSTR* out) {
  const std::wstring d = Wide(pstf::plat::UserDir("").string());
  *out = static_cast<wchar_t*>(calloc(d.size() + 1, sizeof(wchar_t)));
  std::copy(d.begin(), d.end(), *out);
  return d.empty() ? -1 : 0;
}
HINSTANCE ShellExecuteW(HWND, const wchar_t*, const wchar_t* target, const wchar_t*, const wchar_t*, int) {
  Run({"xdg-open", Utf8(target)});
  return nullptr;
}
BOOL PlaySoundW(const wchar_t* wav, HMODULE, DWORD) {
  static pid_t last = 0;  // a new one cuts the last
  if (last > 0) {
    kill(last, SIGTERM);
    waitpid(last, nullptr, 0);
  }
  for (const char* player : {"pw-play", "paplay", "aplay"})
    if (Run({player, File(wav)}, nullptr, &last)) return TRUE;
  return FALSE;
}
BOOL GetOpenFileNameW(OPENFILENAMEW* of) {
  const std::string dir = of->lpstrInitialDir ? File(of->lpstrInitialDir) + "/" : "", title = Utf8(of->lpstrTitle);
  const std::vector<std::string> ways[] = {{"zenity", "--file-selection", "--title=" + title, "--filename=" + dir, "--file-filter=*.lua"},
                                           {"kdialog", "--title", title, "--getopenfilename", dir.empty() ? "." : dir, "*.lua"}};
  for (const auto& way : ways) {
    int p[2];
    if (pipe2(p, O_CLOEXEC) != 0) return FALSE;
    const pid_t pid = fork();
    if (pid == 0) {
      dup2(p[1], 1);
      std::vector<char*> a;
      for (const std::string& s : way) a.push_back(const_cast<char*>(s.c_str()));
      a.push_back(nullptr);
      execvp(a[0], a.data());
      _exit(127);
    }
    close(p[1]);
    std::string got;
    char buf[1024];
    for (ssize_t n; (n = read(p[0], buf, sizeof buf)) > 0;) got.append(buf, static_cast<size_t>(n));
    close(p[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    if (WIFEXITED(st) && WEXITSTATUS(st) == 127) continue;  // not installed
    while (!got.empty() && got.back() == '\n') got.pop_back();
    if (got.empty()) return FALSE;
    Put(Wide(got), of->lpstrFile, of->nMaxFile);
    return TRUE;
  }
  return FALSE;
}
LONG RegGetValueW(void*, const wchar_t*, const wchar_t*, DWORD, DWORD*, void* data, DWORD*) {  // AppsUseLightTheme
  FILE* p = popen("gsettings get org.gnome.desktop.interface color-scheme 2>/dev/null", "re");
  if (!p) return 2;
  char buf[64] = {};
  const bool got = fgets(buf, sizeof buf, p) != nullptr;
  pclose(p);
  if (!got) return 2;
  *static_cast<DWORD*>(data) = strstr(buf, "dark") ? 0 : 1;
  return 0;
}

// ---- command line and resources ----
HANDLE GetStdHandle(DWORD) {
  static OpenFile* const out = new OpenFile(stdout);
  return Give(out);
}
const wchar_t* GetCommandLineW() { return L""; }
wchar_t** CommandLineToArgvW(const wchar_t*, int* argc) {
  static std::vector<wchar_t*> v;
  v.clear();
  for (std::wstring& a : g_args) v.push_back(a.data());
  *argc = static_cast<int>(v.size());
  v.push_back(nullptr);
  return v.data();
}
HRSRC FindResourceW(HMODULE, const wchar_t* name, const wchar_t*) {
  if (name != MAKEINTRESOURCEW(101)) return nullptr;
  g_ini = pstf::plat::EmbeddedIni();
  return g_ini.data();
}
const void* LockResource(HGLOBAL r) { return r; }
DWORD SizeofResource(HMODULE, HRSRC) { return static_cast<DWORD>(g_ini.size()); }

int wWinMain(HINSTANCE, HINSTANCE, PWSTR, int);
int main(int argc, char** argv) {
  signal(SIGPIPE, SIG_IGN);
  setlocale(LC_ALL, "");
  for (int i = 0; i < argc; ++i) g_args.push_back(Wide(argv[i]));
  return wWinMain(nullptr, nullptr, nullptr, SW_SHOWNORMAL);
}

__asm__(
    ".pushsection .rodata\n"
    ".globl pstf_icon_begin\n.globl pstf_icon_end\n"
    "pstf_icon_begin:\n.incbin \"" PSTF_ICON_PATH "\"\n"
    "pstf_icon_end:\n.byte 0\n"
    ".popsection\n");

namespace pstf::plat {
uint64_t GameBase() { return 0; }  // the symbol table comes along with core/install_check.cpp; there is no game in here
}  // namespace pstf::plat
