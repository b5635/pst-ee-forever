// SPDX-License-Identifier: GPL-2.0-or-later
#include "updater_os.h"

#include <winhttp.h>

#include <vector>

namespace upd::os {
namespace {
std::string N(const std::wstring& w) {
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}
std::wstring Tu(pstf::T t, const std::vector<std::string>& args) {
  const std::string s = pstf::Txf(t, args);
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}
}  // namespace

std::wstring LastError(pstf::T what_id) {
  const DWORD e = GetLastError();  // first: building the text below may change it
  const std::wstring what = Tu(what_id, {});
  if (e >= WINHTTP_ERROR_BASE && e <= WINHTTP_ERROR_LAST) {
    if (e == ERROR_WINHTTP_NAME_NOT_RESOLVED || e == ERROR_WINHTTP_CANNOT_CONNECT || e == ERROR_WINHTTP_TIMEOUT)
      return Tu(pstf::T::upd_no_connection, {N(what)});
    return Tu(pstf::T::upd_network_error, {N(what), std::to_string(e)});
  }
  wchar_t buf[256] = {};
  FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0, buf, 255, nullptr);
  std::wstring m = buf;
  while (!m.empty() && (m.back() == L'\n' || m.back() == L'\r' || m.back() == L'.')) m.pop_back();
  return what + L": " + m;
}

bool HttpGet(const std::wstring& url, const wchar_t* accept, const std::function<bool(const char*, DWORD, long long)>& sink,
             std::wstring* err) {
  URL_COMPONENTS uc{sizeof(uc)};
  wchar_t host[256] = {}, path[2048] = {};
  uc.lpszHostName = host;
  uc.dwHostNameLength = 255;
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = 2047;
  if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
    *err = L"bad address " + url;
    return false;
  }
  bool ok = false;
  HINTERNET s = WinHttpOpen(L"pst_forever-options-window", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!s) s = WinHttpOpen(L"pst_forever-options-window", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  HINTERNET c = s ? WinHttpConnect(s, host, uc.nPort, 0) : nullptr;
  HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       WINHTTP_FLAG_SECURE)
                  : nullptr;
  if (s) WinHttpSetTimeouts(s, 10000, 10000, 15000, 30000);
  std::wstring hdr = std::wstring(L"Accept: ") + accept + L"\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
  if (!r || !WinHttpSendRequest(r, hdr.c_str(), static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(r, nullptr)) {
    *err = LastError(pstf::T::upd_download_failed);
  } else {
    DWORD code = 0, sz = sizeof(code);
    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz,
                        WINHTTP_NO_HEADER_INDEX);
    if (code != 200) {
      *err = code == 404 ? Tu(pstf::T::upd_no_release, {}) : code == 403 ? Tu(pstf::T::upd_refused, {})
                                                                       : Tu(pstf::T::upd_answered, {std::to_string(code)});
    } else {
      long long total = 0;
      wchar_t len[32] = {};
      DWORD ls = sizeof(len);
      if (WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, len, &ls, WINHTTP_NO_HEADER_INDEX))
        total = _wtoi64(len);
      std::vector<char> buf(1 << 16);
      ok = true;
      for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(r, buf.data(), static_cast<DWORD>(buf.size()), &got)) {
          *err = LastError(pstf::T::upd_download_failed);
          ok = false;
          break;
        }
        if (!got) break;
        if (!sink(buf.data(), got, total)) {
          ok = false;
          break;
        }
      }
    }
  }
  if (r) WinHttpCloseHandle(r);
  if (c) WinHttpCloseHandle(c);
  if (s) WinHttpCloseHandle(s);
  return ok;
}

// Windows 10 1803+ has bsdtar as System32\tar.exe; it reads zip.
bool Unpack(const std::wstring& zip, const std::wstring& dir, std::wstring* err) {
  wchar_t sys[MAX_PATH] = {};
  GetSystemDirectoryW(sys, MAX_PATH);
  const std::wstring tar = std::wstring(sys) + L"\\tar.exe";
  if (GetFileAttributesW(tar.c_str()) == INVALID_FILE_ATTRIBUTES) {
    *err = Tu(pstf::T::upd_no_tar, {});
    return false;
  }
  std::wstring cmd = L"\"" + tar + L"\" -xf \"" + zip + L"\" -C \"" + dir + L"\"";
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(tar.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    *err = LastError(pstf::T::upd_cannot_unpack);
    return false;
  }
  WaitForSingleObject(pi.hProcess, 120000);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  if (code != 0) {
    *err = Tu(pstf::T::upd_tar_exit, {std::to_string(code)});
    return false;
  }
  return true;
}

}  // namespace upd::os
