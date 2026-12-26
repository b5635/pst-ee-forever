// SPDX-License-Identifier: GPL-2.0-or-later
// Paths and folders for shared code. Our path strings are written with '\\' (the mod's folders under the game folder);
// Local() turns them into what this system opens. Everything here takes such a string.
#pragma once
#include <algorithm>
#include <cctype>
#include <cwctype>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

namespace pstf::plat {

inline std::filesystem::path Local(std::filesystem::path p) {
#ifdef _WIN32
  return p;
#else
  std::string s = p.string();
  std::replace(s.begin(), s.end(), '\\', '/');
  return s;
#endif
}
// The same for a file of the game or of another mod, whose name may be written in other letters than ours (Windows does
// not care). Each folder is listed once, and only when a name is not there as written.
inline std::filesystem::path LocalAnyCase(const std::filesystem::path& p) {
#ifdef _WIN32
  return p;
#else
  static std::mutex mutex;
  static std::map<std::string, std::unordered_map<std::string, std::string>> folders;  // folder -> NAME -> name
  const std::filesystem::path want = Local(p);
  std::error_code e;
  if (std::filesystem::exists(want, e) || !want.has_filename() || !want.has_parent_path() || want == want.parent_path()) return want;
  const std::filesystem::path dir = LocalAnyCase(want.parent_path());
  auto upper = [](std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
  };
  std::lock_guard<std::mutex> l(mutex);
  const auto [folder, fresh] = folders.try_emplace(dir.string());
  if (fresh) {
    std::filesystem::directory_iterator it(dir, e);
    for (const std::filesystem::directory_iterator end; !e && it != end; it.increment(e)) {
      std::string n = it->path().filename().string();
      folder->second.emplace(upper(n), std::move(n));
    }
  }
  const auto it = folder->second.find(upper(want.filename().string()));
  return it == folder->second.end() ? want : dir / it->second;
#endif
}
inline bool Exists(const std::filesystem::path& p) {
  std::error_code e;
  return std::filesystem::exists(Local(p), e);
}
inline uint64_t SizeOf(const std::filesystem::path& p) {  // 0 = no such file
  std::error_code e;
  const auto n = std::filesystem::file_size(Local(p), e);
  return e ? 0 : static_cast<uint64_t>(n);
}
inline bool Remove(const std::filesystem::path& p) {  // false = not there, or it could not be deleted
  std::error_code e;
  return std::filesystem::remove(Local(p), e);
}
inline void MakeDirs(const std::filesystem::path& p) {
  std::error_code e;
  std::filesystem::create_directories(Local(p), e);
}
inline bool Rename(const std::filesystem::path& from, const std::filesystem::path& to) {  // replaces `to`
  std::error_code e;
  std::filesystem::rename(Local(from), Local(to), e);
  return !e;
}

// The names in `dir` that start with `prefix` and end with `suffix` (letters in any case), at most `cap` of them.
inline std::vector<std::wstring> FileNames(const std::filesystem::path& dir, const std::wstring& prefix, const std::wstring& suffix,
                                           size_t cap = static_cast<size_t>(-1)) {
  std::vector<std::wstring> out;
  auto same = [](const std::wstring& name, size_t at, const std::wstring& want) {
    for (size_t i = 0; i < want.size(); ++i)
      if (std::towupper(static_cast<wint_t>(name[at + i])) != std::towupper(static_cast<wint_t>(want[i]))) return false;
    return true;
  };
  std::error_code e;
  std::filesystem::directory_iterator it(Local(dir), e);
  for (const std::filesystem::directory_iterator end; !e && it != end && out.size() < cap; it.increment(e)) {
    std::wstring n = it->path().filename().wstring();
    if (n.size() >= prefix.size() + suffix.size() && same(n, 0, prefix) && same(n, n.size() - suffix.size(), suffix))
      out.push_back(std::move(n));
  }
  return out;
}

}  // namespace pstf::plat
