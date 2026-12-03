// SPDX-License-Identifier: GPL-2.0-or-later
// Install checks of the options window (core/install_check): which Torment.exe, lighting files there.
#include <windows.h>

#include <string>

#include "core/install_check.h"
#include "engine/symbols.h"
#include "mini_test.h"

using namespace pstf;

TEST_CASE("install: Torment.exe is classified by hash, then by CPU (ClassifyExe)") {
  CHECK(ClassifyExe(sym::kExeSha256, kPeMachineX64) == ExeKind::Supported);
  CHECK(ClassifyExe(sym::kExeSha256, 0) == ExeKind::Supported);  // the hash decides
  CHECK(ClassifyExe("", kPeMachineX64) == ExeKind::Unreadable);
  // GOG 2019 build (3.1.x), as installed 2026-11-30: x86, sha256 c54a9fcf...7307.
  CHECK(ClassifyExe("c54a9fcf5af35909008d784cefaf6f56441c00a8e3924e22440e4afd689e7307", kPeMachineX86) == ExeKind::X86);
  CHECK(ClassifyExe("0000", kPeMachineX64) == ExeKind::Other);
  CHECK(ClassifyExe("0000", 0) == ExeKind::Other);
}

TEST_CASE("install: warnings for the exe and for lighting without its files (InstallWarnings)") {
  CHECK(InstallWarnings(ExeKind::Supported, true, 123).empty());
  CHECK(InstallWarnings(ExeKind::Supported, false, 0).empty());  // lighting off: no files needed
  auto w = InstallWarnings(ExeKind::Supported, true, 0);
  CHECK(w.size() == 1);
  CHECK(w[0].find("pst_forever-assets.zip") != std::string::npos);
  w = InstallWarnings(ExeKind::X86, true, 0);
  CHECK(w.size() == 2);
  CHECK(w[0].find("32-bit") != std::string::npos);  // the exe first: without it nothing runs
  CHECK(InstallWarnings(ExeKind::Other, false, 0)[0].find("3.2.2.0") != std::string::npos);
  CHECK(InstallWarnings(ExeKind::Unreadable, false, 0).size() == 1);
  w = InstallWarnings(ExeKind::Supported, true, 123, true);
  CHECK(w.size() == 1);
  CHECK(w[0].find("EEex") != std::string::npos);
}

TEST_CASE("install: EEex files in the game folder are found (OtherLoaders)") {
  wchar_t tmp[MAX_PATH];
  GetTempPathW(MAX_PATH, tmp);
  const std::wstring dir = std::wstring(tmp) + L"pstf_eeex_" + std::to_wstring(GetCurrentProcessId());
  CreateDirectoryW(dir.c_str(), nullptr);
  CHECK(OtherLoaders(dir) == "");
  const std::wstring f = dir + L"\\InfinityLoader.exe", d = dir + L"\\EEex_scripts";
  CloseHandle(CreateFileW(f.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
  CreateDirectoryW(d.c_str(), nullptr);
  CHECK(OtherLoaders(dir) == "InfinityLoader.exe, EEex_scripts");
  DeleteFileW(f.c_str());
  RemoveDirectoryW(d.c_str());
  RemoveDirectoryW(dir.c_str());
}
