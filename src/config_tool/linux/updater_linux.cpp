// SPDX-License-Identifier: GPL-2.0-or-later
// updater_os.h with the two programs every Linux has, curl and tar. No shell in between: a name can't become a command.
// The release is a .7z, which GNU tar can't read: that one is unpacked here (unpack_7z.h); tar stays for a .tar.gz.
#include "updater_os.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <vector>

#include "platform/files.h"
#include "unpack_7z.h"
#include "win_internal.h"

namespace upd::os {
namespace {
using pstf::wincompat::Utf8;
using pstf::wincompat::Wide;
std::wstring Tu(pstf::T t, const std::vector<std::string>& args) { return Wide(pstf::Txf(t, args)); }

// Runs a program, its output to `sink` (false = stop it). Its exit code, 127 = not installed, -1 = stopped.
int Run(const std::vector<std::string>& args, const std::function<bool(const char*, size_t)>& sink) {
  int p[2];
  if (pipe2(p, O_CLOEXEC) != 0) return 127;
  const pid_t pid = fork();
  if (pid == 0) {
    dup2(p[1], 1);
    std::vector<char*> a;
    for (const std::string& s : args) a.push_back(const_cast<char*>(s.c_str()));
    a.push_back(nullptr);
    execvp(a[0], a.data());
    _exit(127);
  }
  close(p[1]);
  bool stopped = pid < 0;
  char buf[1 << 16];
  for (ssize_t n; !stopped && (n = read(p[0], buf, sizeof buf)) > 0;) stopped = !sink(buf, static_cast<size_t>(n));
  close(p[0]);
  if (pid < 0) return 127;
  if (stopped) kill(pid, SIGTERM);
  int st = 0;
  waitpid(pid, &st, 0);
  return stopped ? -1 : WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}
}  // namespace

std::wstring LastError(pstf::T what) {
  wchar_t buf[256] = {};
  FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM, nullptr, GetLastError(), 0, buf, 255, nullptr);
  return Tu(what, {}) + L": " + buf;
}

bool HttpGet(const std::wstring& url, const wchar_t* accept, const std::function<bool(const char*, DWORD, long long)>& sink, std::wstring* err) {
  // The headers come first (-i), one block per redirect: the status and the length are in the last one.
  std::string head;
  bool body = false;
  int status = 0;
  long long total = 0;
  const int code = Run({"curl", "-siL", "--proto", "=https", "--proto-redir", "=https", "--suppress-connect-headers", "--connect-timeout", "10",
                        "--speed-limit", "1", "--speed-time", "30", "-A", "pst_forever-options-window", "-H", "Accept: " + Utf8(accept), "-H",
                        "X-GitHub-Api-Version: 2022-11-28", "--", Utf8(url.c_str())},
                       [&](const char* p, size_t n) {
                         if (body) return status != 200 || sink(p, static_cast<DWORD>(n), total);
                         head.append(p, n);
                         for (size_t end; !body && (end = head.find("\r\n\r\n")) != std::string::npos;) {
                           std::string block = head.substr(0, end + 2);
                           head.erase(0, end + 4);
                           const size_t sp = block.find(' ');
                           status = sp == std::string::npos ? 0 : atoi(block.c_str() + sp);
                           for (char& c : block) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
                           const size_t len = block.find("\r\ncontent-length:");
                           total = len == std::string::npos ? 0 : atoll(block.c_str() + len + 17);
                           body = status >= 200 && !(status >= 300 && status < 400);
                         }
                         return !body || head.empty() || status != 200 || sink(head.data(), static_cast<DWORD>(head.size()), total);
                       });
  if (code == -1) return false;
  if (code != 0) {
    const std::string what = pstf::Tx(pstf::T::upd_download_failed);
    if (code == 127) *err = Wide(what + ": curl?");
    else if (code == 5 || code == 6 || code == 7 || code == 28) *err = Tu(pstf::T::upd_no_connection, {what});
    else *err = Tu(pstf::T::upd_network_error, {what, "curl " + std::to_string(code)});
    return false;
  }
  if (status == 200) return true;
  *err = status == 404 ? Tu(pstf::T::upd_no_release, {}) : status == 403 ? Tu(pstf::T::upd_refused, {}) : Tu(pstf::T::upd_answered, {std::to_string(status)});
  return false;
}

bool Unpack(const std::wstring& archive, const std::wstring& dir, std::wstring* err) {
  const std::string file = pstf::plat::Local(archive).string();
  if (pstf::sevenzip::Is7z(file)) {
    std::string why;
    if (pstf::sevenzip::Unpack(file, pstf::plat::Local(dir).string(), &why)) return true;
    *err = Tu(pstf::T::upd_cannot_unpack, {}) + L": " + Wide(why);
    return false;
  }
  const int code = Run({"tar", "-xf", file, "--no-same-owner", "-C", pstf::plat::Local(dir).string()},
                       [](const char*, size_t) { return true; });
  if (code == 0) return true;
  *err = code == 127 ? Tu(pstf::T::upd_no_tar, {}) : Tu(pstf::T::upd_tar_exit, {std::to_string(code)});
  return false;
}

}  // namespace upd::os
