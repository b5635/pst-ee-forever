// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/platform.h"

#include <windows.h>
#include <mmsystem.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <share.h>

#include <cstdlib>
#include <cstring>

#include "core/install_check.h"

namespace pstf::plat {

const char kSep = '\\';

std::string ExePath() {
  char path[MAX_PATH];
  const DWORD n = GetModuleFileNameA(nullptr, path, MAX_PATH);
  return std::string(path, n);
}
std::string ExeDir() {
  const std::string p = ExePath();
  return p.substr(0, p.find_last_of('\\'));
}
void MakeDir(const std::string& dir) { CreateDirectoryA(dir.c_str(), nullptr); }
bool MoveOver(const std::string& from, const std::string& to) {
  return MoveFileExA(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}
bool CopyOver(const std::string& from, const std::string& to) { return CopyFileA(from.c_str(), to.c_str(), FALSE) != 0; }
FILE* OpenLogFile(const std::string& path, bool append) { return _fsopen(path.c_str(), append ? "a" : "w", _SH_DENYWR); }
FILE* OpenBinary(const std::string& path) {
  FILE* f = nullptr;
  return fopen_s(&f, path.c_str(), "wb") == 0 ? f : nullptr;
}

FILE* OpenRead(const std::filesystem::path& path) { return _wfsopen(path.c_str(), L"rb", _SH_DENYNO); }
std::filesystem::path GameDir() {
  wchar_t path[MAX_PATH];
  const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
  return std::filesystem::path(std::wstring(path, n)).parent_path();
}
int CompareNoCase(const char* a, const char* b) { return _stricmp(a, b); }
int CompareNoCase(const char* a, const char* b, size_t n) { return _strnicmp(a, b, n); }

std::string EmbeddedIni() {
  constexpr int kResDefaults = 101;  // data/pst_forever.ini, embedded by src/core/defaults.rc
  HMODULE self = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&EmbeddedIni), &self);
  HRSRC res = FindResourceW(self, MAKEINTRESOURCEW(kResDefaults), RT_RCDATA);
  HGLOBAL h = res ? LoadResource(self, res) : nullptr;
  const char* p = h ? static_cast<const char*>(LockResource(h)) : nullptr;
  return p ? std::string(p, SizeofResource(self, res)) : std::string();
}

std::string ExeSha256() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return Sha256File(path);
}
const char* WrongExeNote() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return PeMachine(path) == kPeMachineX86 ? " (it is the 32-bit build)" : "";
}

ClockTime LocalClock() {
  SYSTEMTIME t;
  GetLocalTime(&t);
  return {t.wHour, t.wMinute, t.wSecond, t.wMilliseconds};
}
uint64_t TickMs() { return GetTickCount64(); }
double NowMs() {
  static LARGE_INTEGER f{};
  if (!f.QuadPart) QueryPerformanceFrequency(&f);
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return double(c.QuadPart) * 1000.0 / double(f.QuadPart);
}
namespace {
HANDLE g_timer = nullptr;  // high-resolution waitable timer (Windows 10 1803+)
}
bool PreciseWaits() {
  if (!g_timer)
    g_timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  timeBeginPeriod(1);  // whole-ms sleeps would round up to 15.6 ms
  return g_timer != nullptr;
}
bool WaitPrecise(double ms) {
  if (!g_timer) return false;
  LARGE_INTEGER due;
  due.QuadPart = -static_cast<LONGLONG>(ms * 10000.0);  // relative, 100 ns units
  if (!SetWaitableTimerEx(g_timer, &due, 0, nullptr, nullptr, nullptr, 0)) return false;
  WaitForSingleObject(g_timer, 1000);
  return true;
}
std::string EnvVar(const char* name) {
  char* v = nullptr;
  size_t n = 0;
  std::string out;
  if (_dupenv_s(&v, &n, name) == 0 && v) out = v;
  free(v);
  return out;
}
uint32_t DisplayHz() {
  DEVMODEW dm{};
  dm.dmSize = sizeof(dm);
  return EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) ? dm.dmDisplayFrequency : 0;
}
long LastInputAgeMs() {
  LASTINPUTINFO in = {sizeof in, 0};
  return GetLastInputInfo(&in) ? static_cast<long>(GetTickCount() - in.dwTime) : -1;
}

bool KeyDown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
bool OurWindowFocused() {
  DWORD pid = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &pid);
  return pid == GetCurrentProcessId();
}

void ThreadLow() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }
bool ThreadBackground(bool on) {
  return SetThreadPriority(GetCurrentThread(), on ? THREAD_MODE_BACKGROUND_BEGIN : THREAD_MODE_BACKGROUND_END) != 0;
}

std::shared_ptr<void> OpenShared(const std::filesystem::path& path, uint64_t* size) {
  HANDLE raw = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_FLAG_RANDOM_ACCESS, nullptr);
  if (raw == INVALID_HANDLE_VALUE) return nullptr;
  std::shared_ptr<void> h(raw, [](void* p) { CloseHandle(p); });
  LARGE_INTEGER n;
  if (!GetFileSizeEx(raw, &n)) return nullptr;
  *size = static_cast<uint64_t>(n.QuadPart);
  return h;
}
bool ReadShared(void* file, uint64_t at, void* out, size_t n) {
  OVERLAPPED o{};  // on a synchronous handle: this read's own offset
  o.Offset = static_cast<DWORD>(at);
  o.OffsetHigh = static_cast<DWORD>(at >> 32);
  DWORD got = 0;
  return ReadFile(file, out, static_cast<DWORD>(n), &got, &o) && got == n;
}
std::vector<uint8_t> ReadWhole(const std::filesystem::path& path, size_t max) {
  std::vector<uint8_t> v;
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (h == INVALID_HANDLE_VALUE) return v;
  LARGE_INTEGER n{};
  if (GetFileSizeEx(h, &n) && n.QuadPart > 0 && static_cast<uint64_t>(n.QuadPart) < max) {
    v.resize(static_cast<size_t>(n.QuadPart));
    DWORD got = 0;
    if (!ReadFile(h, v.data(), static_cast<DWORD>(v.size()), &got, nullptr) || got != v.size()) v.clear();
  }
  CloseHandle(h);
  return v;
}

bool PlayWav(const std::filesystem::path& path) {
  return PlaySoundW(path.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT) != 0;
}

std::string ProfileGet(const std::string& file, const char* section, const char* key) {
  char buf[2048];
  GetPrivateProfileStringA(section, key, "", buf, sizeof buf, file.c_str());
  return buf;
}
bool ProfileSet(const std::string& file, const char* section, const char* key, const std::string& value) {
  return WritePrivateProfileStringA(section, key, value.c_str(), file.c_str()) != 0;
}
bool StartOptionsWindow() {
  const std::filesystem::path dir = GameDir(), tool = dir / L"pst_forever_config.exe";
  return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", tool.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL)) > 32;
}
int RunOptionsWindowAndWait(const char* arg) {
  const std::filesystem::path dir = GameDir(), tool = dir / L"pst_forever_config.exe";
  if (GetFileAttributesW(tool.c_str()) == INVALID_FILE_ATTRIBUTES) return -1;
  std::wstring cmd = L"\"" + tool.wstring() + L"\" ";
  for (const char* c = arg; *c; ++c) cmd += static_cast<wchar_t>(static_cast<unsigned char>(*c));  // ASCII switches only
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(tool.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) return -1;
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 0;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return static_cast<int>(code);
}
std::filesystem::path UserDir(const std::string& engine_name) {
  PWSTR docs = nullptr;
  std::filesystem::path p;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs))) p = std::filesystem::path(docs) / engine_name;
  CoTaskMemFree(docs);
  return p;
}

bool WriteProtected(void* dst, const void* src, size_t n) {
  DWORD old;
  if (!VirtualProtect(dst, n, PAGE_EXECUTE_READWRITE, &old)) return false;
  std::memcpy(dst, src, n);
  VirtualProtect(dst, n, old, &old);
  FlushInstructionCache(GetCurrentProcess(), dst, n);
  return true;
}
uint8_t* AllocExecNear(uint64_t base, size_t n) {
  // Search downward from just below the image base in 64 KB steps (allocation granularity).
  for (uint64_t a = base - 0x10000; a > base - 0x70000000ull; a -= 0x10000)
    if (void* p = VirtualAlloc(reinterpret_cast<void*>(a), n, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))
      return static_cast<uint8_t*>(p);
  return nullptr;
}
bool InGameImage(uint64_t addr, bool code) {
  const uint64_t base = reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
  const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
  for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
    const uint64_t lo = base + sec->VirtualAddress, hi = lo + sec->Misc.VirtualSize;
    if (addr >= lo && addr < hi) return ((sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0) == code;
  }
  return false;
}
namespace {
constexpr size_t kPage = 4096;
size_t PagesFor(size_t bytes) { return (bytes + kPage - 1) / kPage; }
}
void* AllocBeforeGuard(size_t bytes) {
  const size_t n = PagesFor(bytes) * kPage;
  auto* block = static_cast<uint8_t*>(VirtualAlloc(nullptr, n + kPage, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  DWORD old = 0;
  if (!block) return nullptr;
  VirtualProtect(block + n, kPage, PAGE_NOACCESS, &old);
  return block + n - bytes;
}
void* AllocAfterGuard(size_t bytes) {
  auto* block = static_cast<uint8_t*>(VirtualAlloc(nullptr, kPage + PagesFor(bytes) * kPage, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  DWORD old = 0;
  if (!block) return nullptr;
  VirtualProtect(block, kPage, PAGE_NOACCESS, &old);
  return block + kPage;
}
void FreeBeforeGuard(void* p, size_t bytes) {
  VirtualFree(static_cast<uint8_t*>(p) + bytes - PagesFor(bytes) * kPage, 0, MEM_RELEASE);
}
std::string ModuleAt(uint64_t addr, uint64_t* base) {
  HMODULE mod = nullptr;
  char path[MAX_PATH] = "";
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<const char*>(addr), &mod))
    GetModuleFileNameA(mod, path, MAX_PATH);
  if (base) *base = reinterpret_cast<uint64_t>(mod);
  const char* name = std::strrchr(path, '\\');
  return name ? name + 1 : "";
}

void* GlProc(const char* name) {
  HMODULE gl = GetModuleHandleW(L"opengl32.dll");
  if (!gl) return nullptr;
  if (void* p = reinterpret_cast<void*>(GetProcAddress(gl, name))) return p;
  using WglGet = PROC(WINAPI*)(LPCSTR);
  auto wgl = reinterpret_cast<WglGet>(GetProcAddress(gl, "wglGetProcAddress"));
  void* p = wgl ? reinterpret_cast<void*>(wgl(name)) : nullptr;
  const auto v = reinterpret_cast<intptr_t>(p);
  return v >= -1 && v <= 3 ? nullptr : p;  // wglGetProcAddress's failure values
}
int GlWindowWidth() {
  HMODULE gl = GetModuleHandleW(L"opengl32.dll");
  if (!gl) return 0;
  using GetDcFn = HDC(WINAPI*)();
  auto dc = reinterpret_cast<GetDcFn>(GetProcAddress(gl, "wglGetCurrentDC"));
  HWND wnd = dc && dc() ? WindowFromDC(dc()) : nullptr;
  RECT rc{};
  return wnd && GetClientRect(wnd, &rc) ? rc.right - rc.left : 0;
}
bool GlContextCurrent() {
  HMODULE gl = GetModuleHandleW(L"opengl32.dll");
  using CtxFn = HGLRC(WINAPI*)();
  auto ctx = gl ? reinterpret_cast<CtxFn>(GetProcAddress(gl, "wglGetCurrentContext")) : nullptr;
  return ctx && ctx();
}
namespace {
HMODULE g_openal = nullptr;  // the library LoadOpenAl put in OpenAL32.dll's place
}
void* AlProc(const char* name) {
  HMODULE m = g_openal ? g_openal : GetModuleHandleA("OpenAL32.dll");  // Torment.exe imports it
  return m ? reinterpret_cast<void*>(GetProcAddress(m, name)) : nullptr;
}

bool LoadOpenAl(const std::wstring& library, std::vector<Import>* out, std::string* why) {
  out->clear();
  if (GetFileAttributesW(library.c_str()) == INVALID_FILE_ATTRIBUTES) {
    *why = "pst_forever\\openal\\soft_oal.dll is missing";
    return false;
  }
  HMODULE lib = LoadLibraryW(library.c_str());
  if (!lib) {
    *why = "soft_oal.dll does not load, error " + std::to_string(GetLastError());
    return false;
  }
  auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
  const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (dir.VirtualAddress)
    for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
      if (_stricmp(reinterpret_cast<const char*>(base + d->Name), "OpenAL32.dll") != 0 || !d->OriginalFirstThunk) continue;
      const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
      auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
      for (; names->u1.AddressOfData; ++names, ++slots) {
        const char* name = IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)
                               ? "(by number)" : reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
        void* f = reinterpret_cast<void*>(GetProcAddress(lib, name));
        if (!f) {
          *why = std::string("soft_oal.dll has no ") + name;
          out->clear();
          FreeLibrary(lib);
          return false;
        }
        out->push_back({reinterpret_cast<uint64_t>(&slots->u1.Function), f});
      }
    }
  if (out->empty()) {
    *why = "the program does not import OpenAL32.dll";
    FreeLibrary(lib);
    return false;
  }
  g_openal = lib;
  return true;
}

namespace {
// The slot the game's import of `name` from `library` has in its import table, null when it imports no such thing.
uint64_t* ImportSlot(const char* library, const char* name) {
  auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
  const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!dir.VirtualAddress) return nullptr;
  for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
    if (_stricmp(reinterpret_cast<const char*>(base + d->Name), library) != 0 || !d->OriginalFirstThunk) continue;
    const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
    auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
    for (; names->u1.AddressOfData; ++names, ++slots)
      if (!IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) &&
          std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name, name) == 0)
        return reinterpret_cast<uint64_t*>(&slots->u1.Function);
  }
  return nullptr;
}
void (*g_before_exit)() = nullptr;
void WINAPI ExitAfter(UINT code) {
  if (g_before_exit) g_before_exit();
  ExitProcess(code);
}
}  // namespace

bool FindOpenAlImport(const char* name, Import* out) {
  uint64_t* slot = ImportSlot("OpenAL32.dll", name);
  if (!slot || !*slot) return false;
  *out = {reinterpret_cast<uint64_t>(slot), reinterpret_cast<void*>(*slot)};
  return true;
}

bool BeforeExit(void (*before)(), Import* out) {
  uint64_t* slot = ImportSlot("KERNEL32.dll", "ExitProcess");
  if (!slot) return false;
  g_before_exit = before;
  *out = {reinterpret_cast<uint64_t>(slot), reinterpret_cast<void*>(&ExitAfter)};
  return true;
}

ProcessUse Usage() {
  PROCESS_MEMORY_COUNTERS_EX pm{};
  pm.cb = sizeof pm;
  GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm), sizeof pm);
  DWORD handles = 0;
  GetProcessHandleCount(GetCurrentProcess(), &handles);
  return {pm.PrivateUsage / 1048576.0, pm.WorkingSetSize / 1048576.0, handles, GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS)};
}

}  // namespace pstf::plat
