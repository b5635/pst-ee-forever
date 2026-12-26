// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/text_load.h"

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#else
#include "platform/platform.h"
#endif

#include <fstream>
#include <sstream>

#include "core/lua_locate.h"
#include "core/text.h"
#include "platform/files.h"

namespace pstf {
namespace {

bool ReadFileW(const std::wstring& path, std::string* out) {
  std::ifstream f(plat::Local(path), std::ios::binary);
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
  for (const std::wstring& n : plat::FileNames(root, L"", L"")) {
    std::error_code e;
    if (n[0] == L'.' || !std::filesystem::is_directory(plat::Local(root + n), e)) continue;
    const std::string code = NormalizeLang(Narrow(n));
    if (!code.empty()) r.folders.push_back(code);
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

#ifdef _WIN32
// The game's Documents folder; Linux: platform_linux.cpp's UserDir.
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
#else
std::string ReadGameBaldurLua() {
  std::filesystem::path p = plat::EnvVar("PSTF_BALDUR_LUA");
  if (p.empty()) p = plat::UserDir("Planescape Torment - Enhanced Edition");
  if (p.extension() != ".lua") p /= "Baldur.lua";
  std::string text;
  return ReadFileW(p.wstring(), &text) ? text : "";
}
#endif

}  // namespace pstf
