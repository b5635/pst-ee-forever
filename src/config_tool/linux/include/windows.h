// SPDX-License-Identifier: GPL-2.0-or-later
// The part of Win32 the options window uses, for its Linux build: the window's own sources (../../*.cpp) compile as they
// are. Files and processes: ../win_files.cpp; window, messages, edit fields, message boxes: ../win_window.cpp (Xlib);
// drawing: gdiplus.h, ../gdiplus_cairo.cpp. Only what is used, and only as far as it is used.
// Paths may be written with '\\': every function here turns them (platform/files.h).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <strings.h>

using BYTE = uint8_t;
using WORD = uint16_t;
using DWORD = uint32_t;
using UINT = uint32_t;
using UINT32 = uint32_t;
using INT = int32_t;
using LONG = int32_t;
using BOOL = int;
using HRESULT = int32_t;
using LONGLONG = int64_t;
using ULONGLONG = uint64_t;
using WPARAM = uintptr_t;
using LPARAM = intptr_t;
using LRESULT = intptr_t;
using UINT_PTR = uintptr_t;
using DWORD_PTR = uintptr_t;
using ULONG_PTR = uintptr_t;
using COLORREF = uint32_t;
using PWSTR = wchar_t*;
using LPCWSTR = const wchar_t*;
#define TRUE 1
#define FALSE 0
#define CALLBACK
#define WINAPI
#define MAX_PATH 4096
#define CP_UTF8 65001u

struct WndObj;
struct GdiObj;
struct DcObj;
using HWND = WndObj*;
using HDC = DcObj*;
using HGDIOBJ = GdiObj*;
using HBITMAP = GdiObj*;
using HBRUSH = GdiObj*;
using HFONT = GdiObj*;
using HICON = GdiObj*;
using HCURSOR = GdiObj*;
using HANDLE = void*;
using HINSTANCE = void*;
using HMODULE = void*;
using HRSRC = void*;
using HGLOBAL = void*;
#define INVALID_HANDLE_VALUE (reinterpret_cast<HANDLE>(intptr_t(-1)))

struct POINT { LONG x, y; };
struct SIZE { LONG cx, cy; };
struct RECT { LONG left, top, right, bottom; };

#define LOWORD(v) (static_cast<WORD>(static_cast<uintptr_t>(v) & 0xFFFF))
#define HIWORD(v) (static_cast<WORD>((static_cast<uintptr_t>(v) >> 16) & 0xFFFF))
#define MAKELPARAM(l, h) (static_cast<LPARAM>(static_cast<uint32_t>((static_cast<uint32_t>(h) << 16) | (static_cast<uint32_t>(l) & 0xFFFF))))
#define RGB(r, g, b) (static_cast<COLORREF>((r) | ((g) << 8) | ((b) << 16)))
inline int MulDiv(int a, int b, int c) { return static_cast<int>((static_cast<int64_t>(a) * b + c / 2) / c); }

// --- C runtime names of MSVC ---
#define sscanf_s sscanf
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _wcsicmp(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
inline int _wtoi(const wchar_t* s) { return static_cast<int>(wcstol(s, nullptr, 10)); }

// --- text ---
int MultiByteToWideChar(UINT, DWORD, const char* s, int n, wchar_t* out, int cap);
int WideCharToMultiByte(UINT, DWORD, const wchar_t* s, int n, char* out, int cap, const char*, BOOL*);

// --- files ---
constexpr DWORD INVALID_FILE_ATTRIBUTES = 0xFFFFFFFF, FILE_ATTRIBUTE_DIRECTORY = 0x10, FILE_ATTRIBUTE_NORMAL = 0x80;
constexpr DWORD GENERIC_READ = 0x80000000, GENERIC_WRITE = 0x40000000, FILE_SHARE_READ = 1, OPEN_EXISTING = 3, CREATE_ALWAYS = 2;
constexpr DWORD MOVEFILE_REPLACE_EXISTING = 1, MOVEFILE_WRITE_THROUGH = 8;
struct FILETIME { DWORD dwLowDateTime, dwHighDateTime; };
struct WIN32_FIND_DATAW {
  DWORD dwFileAttributes;
  wchar_t cFileName[1024];
};
struct WIN32_FILE_ATTRIBUTE_DATA {
  DWORD dwFileAttributes;
  FILETIME ftLastWriteTime;
  DWORD nFileSizeHigh, nFileSizeLow;
};
enum GET_FILEEX_INFO_LEVELS { GetFileExInfoStandard };
DWORD GetFileAttributesW(const wchar_t* path);
BOOL GetFileAttributesExW(const wchar_t* path, GET_FILEEX_INFO_LEVELS, WIN32_FILE_ATTRIBUTE_DATA* out);
inline BOOL SetFileAttributesW(const wchar_t*, DWORD) { return TRUE; }
HANDLE FindFirstFileW(const wchar_t* pattern, WIN32_FIND_DATAW* out);  // "DIR\\*", "DIR\\PRE*.EXT", letters in any case
BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW* out);
BOOL FindClose(HANDLE h);
BOOL CreateDirectoryW(const wchar_t* path, void*);
BOOL RemoveDirectoryW(const wchar_t* path);
BOOL DeleteFileW(const wchar_t* path);
BOOL CopyFileW(const wchar_t* from, const wchar_t* to, BOOL fail_if_exists);
BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD);
HANDLE CreateFileW(const wchar_t* path, DWORD access, DWORD, void*, DWORD, DWORD, HANDLE);
BOOL WriteFile(HANDLE f, const void* data, DWORD n, DWORD* wrote, void*);
BOOL CloseHandle(HANDLE h);
DWORD GetTempPathW(DWORD cap, wchar_t* out);  // the user's own cache folder: /tmp is everybody's
DWORD GetModuleFileNameW(HMODULE, wchar_t* out, DWORD cap);
DWORD GetPrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* fallback, wchar_t* out, DWORD cap, const wchar_t* file);
BOOL WritePrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* value, const wchar_t* file);

// --- system ---
constexpr DWORD FORMAT_MESSAGE_FROM_SYSTEM = 0x1000, FORMAT_MESSAGE_IGNORE_INSERTS = 0x200;
struct SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
union LARGE_INTEGER { LONGLONG QuadPart; };
struct STARTUPINFOW { DWORD cb; };
struct PROCESS_INFORMATION { HANDLE hProcess, hThread; };
struct PROCESSENTRY32W { DWORD dwSize; wchar_t szExeFile[1024]; };
constexpr DWORD TH32CS_SNAPPROCESS = 2;
DWORD GetLastError();
DWORD FormatMessageW(DWORD, const void*, DWORD error, DWORD, wchar_t* out, DWORD cap, void*);
void GetLocalTime(SYSTEMTIME* t);
void GetSystemTimeAsFileTime(FILETIME* t);
ULONGLONG GetTickCount64();
inline DWORD GetTickCount() { return static_cast<DWORD>(GetTickCount64()); }
BOOL QueryPerformanceFrequency(LARGE_INTEGER* f);
BOOL QueryPerformanceCounter(LARGE_INTEGER* c);
void Sleep(DWORD ms);
DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* out, DWORD cap);
DWORD GetEnvironmentVariableA(const char* name, char* out, DWORD cap);
BOOL CreateProcessW(const wchar_t* exe, wchar_t* command, void*, void*, BOOL, DWORD, void*, const wchar_t*, STARTUPINFOW*, PROCESS_INFORMATION*);
HANDLE CreateToolhelp32Snapshot(DWORD, DWORD);
BOOL Process32FirstW(HANDLE, PROCESSENTRY32W* out);
BOOL Process32NextW(HANDLE, PROCESSENTRY32W* out);
inline HMODULE GetModuleHandleW(const wchar_t*) { return nullptr; }
inline void* GetProcAddress(HMODULE, const char*) { return nullptr; }
struct KNOWNFOLDERID { int id; };
constexpr KNOWNFOLDERID FOLDERID_Documents{1};  // here: the folder the native game keeps its own in (~/.local/share)
HRESULT SHGetKnownFolderPath(const KNOWNFOLDERID&, DWORD, HANDLE, PWSTR* out);
inline void CoTaskMemFree(void* p) { std::free(p); }
#define SUCCEEDED(hr) ((hr) >= 0)
constexpr int SW_HIDE = 0, SW_SHOWNORMAL = 1, SW_SHOWMAXIMIZED = 3, SW_SHOWNOACTIVATE = 4, SW_SHOW = 5;
HINSTANCE ShellExecuteW(HWND, const wchar_t*, const wchar_t* target, const wchar_t*, const wchar_t*, int);  // xdg-open
constexpr DWORD SND_ASYNC = 1, SND_NODEFAULT = 2, SND_FILENAME = 0x20000;
BOOL PlaySoundW(const wchar_t* wav, HMODULE, DWORD);

// --- command line ---
constexpr DWORD STD_OUTPUT_HANDLE = 1, ATTACH_PARENT_PROCESS = 0xFFFFFFFF;
HANDLE GetStdHandle(DWORD);
inline BOOL AttachConsole(DWORD) { return FALSE; }
const wchar_t* GetCommandLineW();
wchar_t** CommandLineToArgvW(const wchar_t*, int* argc);
inline void* LocalFree(void*) { return nullptr; }

// --- resources: 101 the shipped ini, 1 the icon ---
#define MAKEINTRESOURCEW(i) (reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(i)))
#define RT_RCDATA MAKEINTRESOURCEW(10)
HRSRC FindResourceW(HMODULE, const wchar_t* name, const wchar_t* type);
inline HGLOBAL LoadResource(HMODULE, HRSRC r) { return r; }
const void* LockResource(HGLOBAL r);
DWORD SizeofResource(HMODULE, HRSRC r);
constexpr UINT IMAGE_ICON = 1;
HANDLE LoadImageW(HINSTANCE, const wchar_t* name, UINT, int w, int h, UINT);

// --- window ---
constexpr UINT WM_CREATE = 1, WM_DESTROY = 2, WM_SIZE = 5, WM_ACTIVATE = 6, WM_KILLFOCUS = 8, WM_PAINT = 0xF, WM_CLOSE = 0x10, WM_ERASEBKGND = 0x14,
               WM_SETTINGCHANGE = 0x1A, WM_SETCURSOR = 0x20, WM_GETMINMAXINFO = 0x24, WM_SETFONT = 0x30, WM_KEYDOWN = 0x100, WM_CHAR = 0x102,
               WM_COMMAND = 0x111, WM_TIMER = 0x113, WM_CTLCOLOREDIT = 0x133, WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN = 0x201,
               WM_LBUTTONUP = 0x202, WM_MOUSEWHEEL = 0x20A, WM_MOUSELEAVE = 0x2A3, WM_DPICHANGED = 0x2E0, WM_APP = 0x8000,
               EM_SETSEL = 0xB1, EM_SETCUEBANNER = 0x1501, EN_CHANGE = 0x300;
constexpr int VK_BACK = 8, VK_RETURN = 13, VK_CONTROL = 0x11, VK_ESCAPE = 0x1B, VK_PRIOR = 0x21, VK_NEXT = 0x22, VK_END = 0x23, VK_HOME = 0x24,
              VK_LEFT = 0x25, VK_RIGHT = 0x27, VK_DELETE = 0x2E;
constexpr DWORD WS_CHILD = 0x40000000, WS_VISIBLE = 0x10000000, WS_CLIPCHILDREN = 0x02000000, WS_OVERLAPPEDWINDOW = 0xCF0000, ES_CENTER = 1, ES_AUTOHSCROLL = 0x80;
constexpr int CW_USEDEFAULT = INT32_MIN, WHEEL_DELTA = 120, HTCLIENT = 1, WA_INACTIVE = 0, MK_LBUTTON = 1;
#define GET_WHEEL_DELTA_WPARAM(wp) (static_cast<short>(HIWORD(wp)))
constexpr int SM_CXICON = 11, SM_CYICON = 12, SM_CXSMICON = 49, SM_CYSMICON = 50, LOGPIXELSX = 88;
constexpr UINT SWP_NOZORDER = 4, PM_REMOVE = 1, QS_ALLINPUT = 0x4FF, RDW_INVALIDATE = 1, RDW_ALLCHILDREN = 0x80, RDW_UPDATENOW = 0x100, TME_LEAVE = 2;
#define IDC_ARROW MAKEINTRESOURCEW(32512)
#define IDC_SIZEWE MAKEINTRESOURCEW(32644)
#define IDC_HAND MAKEINTRESOURCEW(32649)
using WNDPROC = LRESULT (*)(HWND, UINT, WPARAM, LPARAM);
using SUBCLASSPROC = LRESULT (*)(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
struct WNDCLASSEXW {
  UINT cbSize;
  WNDPROC lpfnWndProc;
  HINSTANCE hInstance;
  HCURSOR hCursor;
  const wchar_t* lpszClassName;
  HICON hIcon, hIconSm;
};
struct MSG { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; };
struct PAINTSTRUCT { HDC hdc; RECT rcPaint; };
struct MINMAXINFO { POINT ptMinTrackSize; };
struct TRACKMOUSEEVENT { DWORD cbSize, dwFlags; HWND hwndTrack; DWORD dwHoverTime; };
struct INITCOMMONCONTROLSEX { DWORD dwSize, dwICC; };
constexpr DWORD ICC_STANDARD_CLASSES = 0x4000;
inline BOOL InitCommonControlsEx(const INITCOMMONCONTROLSEX*) { return TRUE; }
inline BOOL TrackMouseEvent(TRACKMOUSEEVENT*) { return TRUE; }  // WM_MOUSELEAVE always comes
WORD RegisterClassExW(const WNDCLASSEXW* c);
HWND CreateWindowExW(DWORD, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, HWND parent, void*, HINSTANCE, void*);
BOOL DestroyWindow(HWND w);
BOOL ShowWindow(HWND w, int how);
BOOL UpdateWindow(HWND w);
BOOL SetWindowPos(HWND w, HWND, int x, int y, int cx, int cy, UINT);
BOOL SetWindowTextW(HWND w, const wchar_t* text);
int GetWindowTextW(HWND w, wchar_t* out, int cap);
BOOL GetClientRect(HWND w, RECT* r);
BOOL GetWindowRect(HWND w, RECT* r);
HWND GetParent(HWND w);
HWND SetFocus(HWND w);
HWND GetFocus();
inline HWND SetCapture(HWND) { return nullptr; }  // X keeps the mouse with the window while a button is down
inline BOOL ReleaseCapture() { return TRUE; }
short GetKeyState(int vk);  // VK_CONTROL
int GetSystemMetrics(int what);
UINT_PTR SetTimer(HWND w, UINT_PTR id, UINT ms, void*);
HCURSOR LoadCursorW(HINSTANCE, const wchar_t* id);
HCURSOR SetCursor(HCURSOR c);
BOOL InvalidateRect(HWND w, const RECT* r, BOOL);
BOOL RedrawWindow(HWND w, const RECT*, void*, UINT);
BOOL GetUpdateRect(HWND w, RECT*, BOOL);
BOOL IntersectRect(RECT* out, const RECT* a, const RECT* b);
BOOL SetWindowSubclass(HWND w, SUBCLASSPROC p, UINT_PTR, DWORD_PTR);
LRESULT DefSubclassProc(HWND w, UINT m, WPARAM wp, LPARAM lp);
LRESULT DefWindowProcW(HWND w, UINT m, WPARAM wp, LPARAM lp);
LRESULT SendMessageW(HWND w, UINT m, WPARAM wp, LPARAM lp);
BOOL PostMessageW(HWND w, UINT m, WPARAM wp, LPARAM lp);  // from any thread
void PostQuitMessage(int code);
BOOL GetMessageW(MSG* m, HWND, UINT, UINT);
BOOL PeekMessageW(MSG* m, HWND, UINT, UINT, UINT);
inline BOOL TranslateMessage(const MSG*) { return TRUE; }  // WM_CHAR is queued with its key
LRESULT DispatchMessageW(const MSG* m);
DWORD MsgWaitForMultipleObjects(DWORD, const HANDLE*, BOOL, DWORD ms, DWORD);
constexpr UINT MB_OKCANCEL = 1, MB_YESNOCANCEL = 3, MB_ICONERROR = 0x10, MB_ICONQUESTION = 0x20, MB_ICONWARNING = 0x30;
constexpr int IDOK = 1, IDCANCEL = 2, IDYES = 6, IDNO = 7;
int MessageBoxW(HWND, const wchar_t* text, const wchar_t* title, UINT type);
struct OPENFILENAMEW {
  DWORD lStructSize;
  HWND hwndOwner;
  const wchar_t *lpstrFilter, *lpstrInitialDir, *lpstrTitle;
  wchar_t* lpstrFile;
  DWORD nMaxFile, Flags;
};
constexpr DWORD OFN_NOCHANGEDIR = 8, OFN_PATHMUSTEXIST = 0x800, OFN_FILEMUSTEXIST = 0x1000;
BOOL GetOpenFileNameW(OPENFILENAMEW* of);  // zenity or kdialog
// The light or dark theme of the desktop: the one registry value the window reads.
#define HKEY_CURRENT_USER nullptr
constexpr DWORD RRF_RT_REG_DWORD = 0x10;
LONG RegGetValueW(void*, const wchar_t*, const wchar_t* value, DWORD, DWORD*, void* data, DWORD* size);
HRESULT DwmSetWindowAttribute(HWND w, DWORD attribute, const void* v, DWORD size);  // 20 = dark title bar

// --- GDI ---
constexpr int DEFAULT_GUI_FONT = 17;
constexpr DWORD SRCCOPY = 0xCC0020, BI_RGB = 0, DIB_RGB_COLORS = 0;
constexpr UINT SPI_GETNONCLIENTMETRICS = 41, PW_RENDERFULLCONTENT = 2;
struct LOGFONTW { LONG lfHeight; };
struct NONCLIENTMETRICSW { UINT cbSize; LOGFONTW lfMessageFont; };
#pragma pack(push, 2)
struct BITMAPFILEHEADER { WORD bfType; DWORD bfSize; WORD bfReserved1, bfReserved2; DWORD bfOffBits; };
#pragma pack(pop)
struct BITMAPINFOHEADER {
  DWORD biSize;
  LONG biWidth, biHeight;
  WORD biPlanes, biBitCount;
  DWORD biCompression, biSizeImage;
  LONG biXPelsPerMeter, biYPelsPerMeter;
  DWORD biClrUsed, biClrImportant;
};
struct BITMAPINFO { BITMAPINFOHEADER bmiHeader; };
BOOL SystemParametersInfoW(UINT, UINT, void* out, UINT);
HFONT CreateFontIndirectW(const LOGFONTW* f);
HGDIOBJ GetStockObject(int);
HBRUSH CreateSolidBrush(COLORREF c);
BOOL DeleteObject(HGDIOBJ o);
HDC GetDC(HWND w);  // null = no window: screen facts only
int ReleaseDC(HWND w, HDC dc);
int GetDeviceCaps(HDC, int what);  // LOGPIXELSX
HDC CreateCompatibleDC(HDC);
BOOL DeleteDC(HDC dc);
HBITMAP CreateCompatibleBitmap(HDC, int w, int h);
HBITMAP CreateDIBSection(HDC, const BITMAPINFO* bi, UINT, void** bits, HANDLE, DWORD);
HGDIOBJ SelectObject(HDC dc, HGDIOBJ o);
BOOL BitBlt(HDC to, int x, int y, int w, int h, HDC from, int sx, int sy, DWORD);
BOOL PrintWindow(HWND w, HDC to, UINT);
inline BOOL GdiFlush() { return TRUE; }
COLORREF SetTextColor(HDC dc, COLORREF c);
COLORREF SetBkColor(HDC dc, COLORREF c);
HDC BeginPaint(HWND w, PAINTSTRUCT* ps);
BOOL EndPaint(HWND w, const PAINTSTRUCT* ps);
