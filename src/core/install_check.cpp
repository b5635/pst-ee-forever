// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/install_check.h"

#include <windows.h>
#include <bcrypt.h>

#include "engine/symbols.h"

namespace pstf {

ExeKind ClassifyExe(const std::string& sha256, uint16_t machine) {
  if (sha256.empty()) return ExeKind::Unreadable;
  if (sha256 == sym::kExeSha256) return ExeKind::Supported;
  return machine == kPeMachineX86 ? ExeKind::X86 : ExeKind::Other;
}

std::vector<std::string> InstallWarnings(ExeKind exe, bool lighting_on, size_t baked_areas, bool eeex) {
  std::vector<std::string> w;
  switch (exe) {
    case ExeKind::Supported:
      break;
    case ExeKind::Unreadable:
      w.push_back("Couldn't read Torment.exe to check its version.");
      break;
    case ExeKind::X86:
      w.push_back("This Torment.exe is the old 32-bit build. PST Forever needs the 64-bit GOG 3.2.2.0 build, so "
                  "the mod stays off. Update the game in GOG Galaxy or reinstall it from a current GOG installer.");
      break;
    case ExeKind::Other:
      w.push_back("This Torment.exe isn't the GOG 3.2.2.0 build PST Forever is made for, so the mod stays off. "
                  "Other versions (Steam, older GOG builds) aren't supported.");
      break;
  }
  if (lighting_on && baked_areas == 0)
    w.push_back("Lighting is on, but the lighting files aren't installed, so it stays off in game. Download "
                "them from the mod's Nexus Mods page and unzip them into the game folder.");
  if (eeex)
    w.push_back("EEex is installed here. It changes the same parts of the game as PST Forever, and the two haven't been "
                "tested together. If you start the game through InfinityLoader and something breaks, start Torment.exe "
                "directly or take one of them out.");
  return w;
}

std::string OtherLoaders(const std::wstring& game) {
  std::string found;
  for (const char* f : {"InfinityLoader.exe", "InfinityLoader.db", "InfinityLoaderDLL.dll", "EEex.dll", "EEex_scripts"}) {
    if (GetFileAttributesW((game + L"\\" + std::wstring(f, f + std::char_traits<char>::length(f))).c_str()) ==
        INVALID_FILE_ATTRIBUTES)
      continue;
    found += (found.empty() ? "" : ", ") + std::string(f);
  }
  return found;
}

std::string Sha256File(const wchar_t* path) {
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return {};
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE h = nullptr;
  std::string hex;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
      BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) {
    std::vector<unsigned char> buf(1 << 20);
    DWORD got = 0;
    bool ok = true;
    while (ReadFile(f, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr) && got > 0)
      ok &= BCryptHashData(h, buf.data(), got, 0) == 0;
    unsigned char digest[32];
    if (ok && BCryptFinishHash(h, digest, 32, 0) == 0) {
      static const char* k = "0123456789abcdef";
      for (unsigned char b : digest) {
        hex += k[b >> 4];
        hex += k[b & 15];
      }
    }
  }
  if (h) BCryptDestroyHash(h);
  if (alg) BCryptCloseAlgorithmProvider(alg, 0);
  CloseHandle(f);
  return hex;
}

uint16_t PeMachine(const wchar_t* path) {
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return 0;
  unsigned char head[1024];
  DWORD got = 0;
  uint16_t machine = 0;
  if (ReadFile(f, head, sizeof(head), &got, nullptr) && got >= 0x40 && head[0] == 'M' && head[1] == 'Z') {
    const uint32_t pe = head[0x3C] | head[0x3D] << 8 | head[0x3E] << 16 | uint32_t(head[0x3F]) << 24;
    if (pe + 6 <= got && head[pe] == 'P' && head[pe + 1] == 'E' && head[pe + 2] == 0 && head[pe + 3] == 0)
      machine = static_cast<uint16_t>(head[pe + 4] | head[pe + 5] << 8);
  }
  CloseHandle(f);
  return machine;
}

size_t CountBakedAreas(const std::wstring& dir) {
  size_t n = 0;
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return 0;
  do {
    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
    const std::wstring f = dir + L"\\" + fd.cFileName + L"\\lights.txt";
    if (GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES) ++n;
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  return n;
}

}  // namespace pstf
