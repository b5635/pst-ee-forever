// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/install_check.h"

#include <fstream>

#include "core/sha256.h"
#include "core/text_en.h"
#include "engine/symbols.h"
#include "platform/files.h"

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
      w.push_back(Tx(T::inst_unreadable));
      break;
    case ExeKind::X86:
      w.push_back(Tx(T::inst_x86));
      break;
    case ExeKind::Other:
      w.push_back(Tx(T::inst_other));
      break;
  }
  if (lighting_on && baked_areas == 0)
    w.push_back(Tx(T::inst_no_lighting));
  if (eeex)
    w.push_back(Tx(T::inst_eeex));
  return w;
}

std::string OtherLoaders(const std::wstring& game) {
  std::string found;
  for (const char* f : {"InfinityLoader.exe", "InfinityLoader.db", "InfinityLoaderDLL.dll", "EEex.dll", "EEex_scripts"}) {
    if (!plat::Exists(game + L"\\" + std::wstring(f, f + std::char_traits<char>::length(f)))) continue;
    found += (found.empty() ? "" : ", ") + std::string(f);
  }
  return found;
}

std::string Sha256File(const wchar_t* path) {
  std::ifstream f(plat::Local(path), std::ios::binary);
  if (!f) return {};
  Sha256 h;
  std::vector<char> buf(1 << 20);
  while (f.read(buf.data(), static_cast<std::streamsize>(buf.size())) || f.gcount() > 0) h.Add(buf.data(), static_cast<size_t>(f.gcount()));
  return f.bad() ? std::string() : h.Hex();
}

uint16_t PeMachine(const wchar_t* path) {
  std::ifstream f(plat::Local(path), std::ios::binary);
  unsigned char head[1024] = {};
  f.read(reinterpret_cast<char*>(head), sizeof(head));
  const size_t got = static_cast<size_t>(f.gcount());
  if (got < 0x40 || head[0] != 'M' || head[1] != 'Z') return 0;
  const uint32_t pe = head[0x3C] | head[0x3D] << 8 | head[0x3E] << 16 | uint32_t(head[0x3F]) << 24;
  if (pe > got || pe + 6 > got || head[pe] != 'P' || head[pe + 1] != 'E' || head[pe + 2] != 0 || head[pe + 3] != 0) return 0;
  return static_cast<uint16_t>(head[pe + 4] | head[pe + 5] << 8);
}

size_t CountBakedAreas(const std::wstring& dir) {
  size_t n = 0;
  for (const std::wstring& a : plat::FileNames(dir, L"", L"")) n += plat::Exists(dir + L"\\" + a + L"\\lights.txt") ? 1 : 0;
  return n;
}

}  // namespace pstf
