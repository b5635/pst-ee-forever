// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/text_load.h"

#include <windows.h>
#include <shlobj.h>

#include <fstream>
#include <sstream>

#include "core/lua_locate.h"
#include "core/text.h"

namespace pstf {
namespace {

bool ReadFileW(const std::wstring& path, std::string* out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  *out = ss.str();
  return true;
}

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }  // language codes are ASCII

std::string Narrow(const std::wstring& s) {
  std::string o;
  for (wchar_t c : s) o += (c < 128) ? static_cast<char>(c) : '?';
  return o;
}

}  // namespace

std::string LanguageLoad::Line() const {
  std::string s = "text: " + lang + " (game " + (game.empty() ? "?" : game) + ", setting " +
                  (setting.empty() ? "auto" : setting) + ", folders:";
  for (const std::string& f : folders) s += " " + f;
  if (folders.empty()) s += " none";
  s += "): " + std::to_string(texts) + " texts replaced";
  if (!notes.empty()) s += ", " + std::to_string(notes.size()) + " note(s)";
  return s;
}

LanguageLoad LoadLanguage(const std::wstring& game_dir, const std::string& setting, const std::string& baldur_lua,
                          const std::string& schema) {
  LanguageLoad r;
  r.setting = setting;
  r.game = BaldurLanguage(baldur_lua);
  SetIniSchema(schema);
  const std::wstring root = game_dir + L"\\pst_forever\\lang\\";
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((root + L"*").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
      const std::string code = NormalizeLang(Narrow(fd.cFileName));
      if (!code.empty()) r.folders.push_back(code);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  r.lang = PickLanguage(setting, r.game, r.folders);
  TextMap table;
  if (r.lang != "en_US") {
    std::string text;
    if (ReadFileW(root + Wide(r.lang) + L"\\strings.tra", &text)) {
      std::vector<TraError> errors;
      table = ParseTra(text, &errors);
      for (const TraError& e : errors) r.notes.push_back("strings.tra line " + std::to_string(e.line) + ": " + e.what);
    } else {
      r.notes.push_back("no strings.tra in lang\\" + r.lang + ": English");
      r.lang = "en_US";
    }
  }
  for (const std::string& n : SetActiveText(r.lang, std::move(table))) r.notes.push_back("refused " + n);
  r.texts = ActiveTextSize();
  return r;
}

std::string ReadGameBaldurLua() {
  std::wstring path;
  wchar_t env[MAX_PATH];
  const DWORD n = GetEnvironmentVariableW(L"PSTF_BALDUR_LUA", env, MAX_PATH);
  if (n > 0 && n < MAX_PATH) {
    path = LuaFileFromPick(env);
  } else {
    PWSTR docs = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs))) path = JoinPath(docs, kLuaSubPath);
    CoTaskMemFree(docs);
  }
  std::string text;
  if (path.empty() || !ReadFileW(path, &text)) return "";
  return text;
}

}  // namespace pstf
