// SPDX-License-Identifier: GPL-2.0-or-later
#include "updater.h"

#include <tlhelp32.h>

#include <filesystem>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "core/install_check.h"
#include "core/text_en.h"
#include "platform/files.h"
#include "updater_os.h"

#ifndef PSTF_VERSION
#define PSTF_VERSION "dev"
#endif

namespace upd {

namespace {
constexpr const wchar_t* kApiHost = L"api.github.com";
constexpr const wchar_t* kApiPath = L"/repos/b5635/pst-ee-forever/releases/latest";
constexpr const wchar_t* kApiList = L"/repos/b5635/pst-ee-forever/releases?per_page=30";
#ifdef _WIN32
constexpr wchar_t kMainFile[] = L"pst_forever.dll", kGameExe[] = L"Torment.exe", kToolExe[] = L"pst_forever_config.exe";
constexpr bool kLinux = false;
#else
constexpr wchar_t kMainFile[] = L"libpst_forever.so", kGameExe[] = L"Torment", kToolExe[] = L"pst_forever_config";
constexpr bool kLinux = true;
#endif

std::mutex g_mu;
Status g_st;
std::wstring g_staging;  // unpacked release, ready to install

std::wstring W(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}

std::string N(const std::wstring& w) {
  if (w.empty()) return std::string();
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}
// A message for the player in the active language (core/text_en.h).
std::wstring Tu(pstf::T t, const std::vector<std::string>& args) { return W(pstf::Txf(t, args)); }

std::string U8(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}

void Set(HWND notify, const std::function<void(Status&)>& f) {
  {
    std::lock_guard<std::mutex> lk(g_mu);
    f(g_st);
  }
  if (notify) PostMessageW(notify, kMsgUpdate, 0, 0);
}

std::wstring TempDir() {
  wchar_t t[MAX_PATH] = {};
  GetTempPathW(MAX_PATH, t);
  return std::wstring(t) + L"pst_forever_update";
}

void RemoveTree(const std::wstring& dir) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      const std::wstring n = fd.cFileName;
      if (n == L"." || n == L"..") continue;
      const std::wstring p = dir + L"\\" + n;
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveTree(p);
      else {
        SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(p.c_str());
      }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  RemoveDirectoryW(dir.c_str());
}

void ListFiles(const std::wstring& root, const std::wstring& rel, std::vector<std::wstring>* out) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((root + (rel.empty() ? L"" : L"\\" + rel) + L"\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    const std::wstring n = fd.cFileName;
    if (n == L"." || n == L"..") continue;
    const std::wstring r = rel.empty() ? n : rel + L"\\" + n;
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ListFiles(root, r, out);
    else out->push_back(r);
  } while (FindNextFileW(h, &fd));
  FindClose(h);
}

bool Unpack(const std::wstring& archive, const std::wstring& dir, std::wstring* err) {
  RemoveTree(dir);
  CreateDirectoryW(dir.c_str(), nullptr);
  return os::Unpack(archive, dir, err);
}

bool EnsureDirs(const std::wstring& path) {  // every folder above the file
  for (size_t i = 0; (i = path.find(L'\\', i + 1)) != std::wstring::npos;) {
    const std::wstring d = path.substr(0, i);
    if (d.size() > 2) CreateDirectoryW(d.c_str(), nullptr);
  }
  return true;
}

std::wstring SelfPath() {
  wchar_t p[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, p, MAX_PATH);
  return p;
}

bool InstallFrom(const std::wstring& staging, const std::wstring& game, int* copied, std::wstring* err) {
  std::vector<std::wstring> files;
  ListFiles(staging, L"", &files);
  std::vector<std::wstring> use;
  bool has_dll = false;
  for (const std::wstring& f : files)
    if (pstf::SafeInstallPath(U8(f))) {
      use.push_back(f);
      has_dll = has_dll || _wcsicmp(f.c_str(), kMainFile) == 0;
    }
  if (!has_dll) {
    *err = Tu(pstf::T::upd_not_release, {});
    return false;
  }
  if (GameRunning()) {
    *err = Tu(pstf::T::upd_close_game, {});
    return false;
  }
  const std::wstring self = SelfPath();
  *copied = 0;
  std::wstring failed;
  for (const std::wstring& f : use) {
    const std::wstring src = staging + L"\\" + f, dst = game + L"\\" + f;
    EnsureDirs(dst);
    std::error_code ec;
    if (std::filesystem::equivalent(pstf::plat::Local(dst), pstf::plat::Local(self), ec)) {  // this running exe: move it aside, the new one takes its name
      const std::wstring old = dst + L".old";
      DeleteFileW(old.c_str());
      if (!MoveFileExW(dst.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        failed += L"\n" + f;
        continue;
      }
    }
    SetFileAttributesW(dst.c_str(), FILE_ATTRIBUTE_NORMAL);
    if (CopyFileW(src.c_str(), dst.c_str(), FALSE)) ++*copied;
    else failed += L"\n" + f;
  }
  if (!failed.empty()) {
    *err = Tu(pstf::T::upd_not_replaced, {N(failed)});
    return false;
  }
  return true;
}
}  // namespace

// PSTF_FAKE_VERSION=v0.1.0 pretends to be an older build: shows the update band against the real latest release.
const char* Version() {
  static const std::string v = [] {
    char buf[64] = {};
    return GetEnvironmentVariableA("PSTF_FAKE_VERSION", buf, sizeof(buf)) ? std::string(buf) : std::string(PSTF_VERSION);
  }();
  return v.c_str();
}

Status Get() {
  std::lock_guard<std::mutex> lk(g_mu);
  return g_st;
}

bool GameRunning() {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return false;
  PROCESSENTRY32W pe{sizeof(pe)};
  bool found = false;
  for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe))
    found = _wcsicmp(pe.szExeFile, kGameExe) == 0;
  CloseHandle(snap);
  return found;
}

void Check(HWND notify, bool manual) {
  {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_st.state == State::Checking || g_st.state == State::Downloading || g_st.state == State::Installing) return;
    g_st = Status{};
    g_st.state = State::Checking;
    g_st.manual = manual;
  }
  std::thread([notify, manual] {
    std::string body;
    std::wstring err;
    const bool ok = os::HttpGet(std::wstring(L"https://") + kApiHost + kApiPath, L"application/vnd.github+json",
                            [&](const char* p, DWORD n, long long) {
                              body.append(p, n);
                              return body.size() < (8u << 20);
                            },
                            &err);
    const auto rel = ok ? pstf::ParseLatestRelease(body, kLinux) : std::nullopt;
    const bool newer = rel && pstf::IsNewer(rel->tag, Version());
    using Notes = std::vector<pstf::ReleaseNotes>;
    const auto latest = std::make_shared<const Notes>(newer ? pstf::ParseNewerNotes(body, Version(), rel->tag) : Notes{});
    Set(notify, [&](Status& s) {
      s.manual = manual;
      if (!ok) {
        s.state = State::Failed;
        s.error = err;
      } else if (!rel) {
        s.state = State::Failed;
        s.error = Tu(pstf::T::upd_no_zip, {});
      } else {
        s.rel = *rel;
        s.notes = latest;
        s.state = newer ? State::Available : State::UpToDate;
      }
    });
    if (!newer) return;
    // the releases in between, for somebody who skipped a few; without an answer the latest one's notes stay
    std::string list;
    std::wstring ignored;
    Notes all;
    if (os::HttpGet(std::wstring(L"https://") + kApiHost + kApiList, L"application/vnd.github+json",
                [&](const char* p, DWORD n, long long) {
                  list.append(p, n);
                  return list.size() < (8u << 20);
                },
                &ignored))
      all = pstf::ParseNewerNotes(list, Version(), rel->tag);
    Set(notify, [&](Status& s) {
      if (s.rel.tag != rel->tag) return;  // checked again meanwhile
      if (!all.empty()) s.notes = std::make_shared<const Notes>(std::move(all));
      s.notes_done = true;
    });
  }).detach();
}

void Download(HWND notify) {
  pstf::ReleaseInfo rel;
  {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_st.state != State::Available && !(g_st.state == State::Failed && !g_st.rel.asset_url.empty())) return;
    rel = g_st.rel;
    g_st.state = State::Downloading;
    g_st.got = 0;
    g_st.total = rel.asset_size;
    g_st.error.clear();
  }
  std::thread([notify, rel] {
    const std::wstring dir = TempDir();
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring zip = dir + L"\\" + W(rel.asset_name);
    std::wstring err;
    HANDLE f = CreateFileW(zip.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    bool ok = f != INVALID_HANDLE_VALUE;
    if (!ok) err = os::LastError(pstf::T::upd_cannot_save);
    ULONGLONG last = 0;
    long long got = 0;
    if (ok)
      ok = os::HttpGet(W(rel.asset_url), L"application/octet-stream",
                   [&](const char* p, DWORD n, long long total) {
                     DWORD w = 0;
                     if (!WriteFile(f, p, n, &w, nullptr) || w != n) {
                       err = os::LastError(pstf::T::upd_cannot_save);
                       return false;
                     }
                     got += n;
                     const ULONGLONG now = GetTickCount64();
                     if (now - last > 100) {
                       last = now;
                       Set(notify, [&](Status& s) {
                         s.got = got;
                         if (total > 0) s.total = total;
                       });
                     }
                     return got < (512ll << 20);
                   },
                   &err);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (ok && !rel.sha256.empty() && pstf::Sha256File(pstf::plat::Local(zip).wstring().c_str()) != rel.sha256) {
      ok = false;
      err = Tu(pstf::T::upd_damaged, {});
    }
    const std::wstring staging = dir + L"\\files";
    if (ok) ok = Unpack(zip, staging, &err);
    DeleteFileW(zip.c_str());
    Set(notify, [&](Status& s) {
      if (ok) {
        s.state = State::Ready;
        g_staging = staging;
      } else {
        s.state = State::Failed;
        s.error = err;
      }
    });
  }).detach();
}

bool Install(const std::wstring& game, std::wstring* err) {
  std::wstring staging;
  {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_st.state != State::Ready) return *err = Tu(pstf::T::upd_nothing, {}), false;
    g_st.state = State::Installing;
    staging = g_staging;
  }
  int n = 0;
  const bool ok = InstallFrom(staging, game, &n, err);
  std::lock_guard<std::mutex> lk(g_mu);
  if (ok) {
    RemoveTree(TempDir());
    g_st.state = State::Idle;
  } else {
    g_st.state = GameRunning() ? State::Ready : State::Failed;  // close the game and click again
    g_st.error = *err;
  }
  return ok;
}

void Dismiss() {
  std::lock_guard<std::mutex> lk(g_mu);
  if (g_st.state == State::Downloading || g_st.state == State::Installing || g_st.state == State::Checking) return;
  g_st.state = State::Idle;
}

void CleanupOld(const std::wstring& game) {
  const std::wstring old = game + L"\\" + kToolExe + L".old";
  for (int i = 0; i < 20 && GetFileAttributesW(old.c_str()) != INVALID_FILE_ATTRIBUTES && !DeleteFileW(old.c_str()); ++i)
    Sleep(100);  // the old window may still be closing
}

int CliCheck(void (*print)(const std::wstring&)) {
  Check(nullptr, true);
  for (int i = 0; i < 300 && Get().state == State::Checking; ++i) Sleep(100);
  const Status s = Get();
  if (s.state == State::Failed || s.state == State::Checking) {
    print(L"update: " + (s.error.empty() ? std::wstring(L"no answer") : s.error));
    return 6;
  }
  print(L"update: have " + W(Version()) + L", latest " + W(s.rel.tag) + (s.state == State::Available ? L" (newer)" : L" (not newer)") +
        L", " + W(s.rel.asset_url) + L", " + std::to_wstring(s.rel.asset_size) + L" bytes, sha256 " +
        (s.rel.sha256.empty() ? L"none" : W(s.rel.sha256)));
  if (s.state == State::Available) {
    for (int i = 0; i < 300 && !Get().notes_done; ++i) Sleep(100);
    const Status n = Get();
    for (const pstf::ReleaseNotes& r : *n.notes) {
      print(L"update: notes " + W(r.tag) + L" " + W(r.date) + L", " + std::to_wstring(r.lines.size()) + L" lines");
      for (const pstf::NoteLine& l : r.lines)
        print((l.kind == pstf::NoteLine::Heading ? L"  # " : l.kind == pstf::NoteLine::Item ? L"  - " : L"  ") + W(l.title) +
              (l.title.empty() || l.text.empty() ? L"" : L" | ") + W(l.text));
    }
  }
  return 0;
}

int CliInstallZip(const std::wstring& zip, const std::wstring& game, void (*print)(const std::wstring&)) {
  std::wstring err;
  const std::wstring staging = TempDir() + L"\\files";
  CreateDirectoryW(TempDir().c_str(), nullptr);
  int n = 0;
  if (!Unpack(zip, staging, &err) || !InstallFrom(staging, game, &n, &err)) {
    print(L"update: " + err);
    return 4;
  }
  RemoveTree(TempDir());
  print(L"update: installed " + std::to_wstring(n) + L" files from " + zip + L" into " + game);
  return 0;
}

}  // namespace upd
