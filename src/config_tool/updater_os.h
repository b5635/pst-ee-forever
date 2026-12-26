// SPDX-License-Identifier: GPL-2.0-or-later
// What updater.cpp needs from the system: updater_win.cpp (WinHTTP, Windows' tar.exe), linux/updater_linux.cpp (curl, tar).
#pragma once
#include <windows.h>

#include <functional>
#include <string>

#include "core/text_en.h"

namespace upd::os {

std::wstring LastError(pstf::T what);  // "WHAT: the system's words for its last error"
// GET url over HTTPS; the body goes to `sink` (data, bytes, bytes in all or 0). Follows GitHub's redirect to its download
// host. false + err on failure.
bool HttpGet(const std::wstring& url, const wchar_t* accept, const std::function<bool(const char*, DWORD, long long)>& sink, std::wstring* err);
bool Unpack(const std::wstring& archive, const std::wstring& dir, std::wstring* err);  // into an empty folder

}  // namespace upd::os
