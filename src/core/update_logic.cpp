// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/update_logic.h"

#include <cctype>
#include <map>
#include <memory>
#include <vector>

namespace pstf {

std::optional<std::array<int, 3>> ParseVersion(std::string_view s) {
  if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.remove_prefix(1);
  std::array<int, 3> v{};
  for (int part = 0; part < 3; ++part) {
    if (s.empty() || !std::isdigit(static_cast<unsigned char>(s[0]))) return std::nullopt;
    long n = 0;
    while (!s.empty() && std::isdigit(static_cast<unsigned char>(s[0]))) {
      n = n * 10 + (s[0] - '0');
      if (n > 1000000) return std::nullopt;
      s.remove_prefix(1);
    }
    v[part] = static_cast<int>(n);
    if (part < 2) {
      if (s.empty() || s[0] != '.') return std::nullopt;
      s.remove_prefix(1);
    }
  }
  if (!s.empty() && s[0] != '-' && s[0] != '+') return std::nullopt;  // "-3-gabc" (past the tag) is fine
  return v;
}

bool IsNewer(std::string_view latest, std::string_view have) {
  const auto a = ParseVersion(latest), b = ParseVersion(have);
  return a && b && *a > *b;
}

// ---- a small JSON reader: enough for GitHub's release object --------------------------------------
namespace {
struct Json {
  enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
  bool b = false;
  double n = 0;
  std::string s;
  std::vector<Json> arr;
  std::map<std::string, Json> obj;
  const Json* get(const char* k) const {
    auto it = obj.find(k);
    return it == obj.end() ? nullptr : &it->second;
  }
  std::string str(const char* k) const {
    const Json* j = get(k);
    return j && j->kind == Str ? j->s : std::string();
  }
};

struct Reader {
  std::string_view t;
  size_t i = 0;
  int depth = 0;
  bool bad = false;
  void ws() {
    while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) ++i;
  }
  bool eat(char c) {
    ws();
    if (i < t.size() && t[i] == c) {
      ++i;
      return true;
    }
    return false;
  }
  static void put_utf8(std::string& o, unsigned cp) {
    if (cp < 0x80) o += static_cast<char>(cp);
    else if (cp < 0x800) o += static_cast<char>(0xC0 | (cp >> 6)), o += static_cast<char>(0x80 | (cp & 0x3F));
    else if (cp < 0x10000)
      o += static_cast<char>(0xE0 | (cp >> 12)), o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)),
          o += static_cast<char>(0x80 | (cp & 0x3F));
    else
      o += static_cast<char>(0xF0 | (cp >> 18)), o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)),
          o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)), o += static_cast<char>(0x80 | (cp & 0x3F));
  }
  unsigned hex4() {
    if (i + 4 > t.size()) return bad = true, 0u;
    unsigned v = 0;
    for (int k = 0; k < 4; ++k) {
      const char c = t[i++];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= c - '0';
      else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
      else return bad = true, 0u;
    }
    return v;
  }
  std::string string() {
    std::string o;
    ++i;  // the opening quote
    while (i < t.size() && t[i] != '"') {
      char c = t[i++];
      if (c != '\\') {
        o += c;
        continue;
      }
      if (i >= t.size()) break;
      c = t[i++];
      switch (c) {
        case 'n': o += '\n'; break;
        case 't': o += '\t'; break;
        case 'r': o += '\r'; break;
        case 'b': o += '\b'; break;
        case 'f': o += '\f'; break;
        case 'u': {
          unsigned cp = hex4();
          if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < t.size() && t[i] == '\\' && t[i + 1] == 'u') {
            i += 2;
            const unsigned lo = hex4();
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          }
          put_utf8(o, cp);
          break;
        }
        default: o += c;
      }
    }
    if (i >= t.size()) bad = true;
    else ++i;
    return o;
  }
  Json value() {
    Json j;
    ws();
    if (i >= t.size() || ++depth > 64) return bad = true, j;
    const char c = t[i];
    if (c == '{') {
      ++i;
      j.kind = Json::Obj;
      if (!eat('}')) {
        do {
          ws();
          if (i >= t.size() || t[i] != '"') return bad = true, j;
          std::string k = string();
          if (!eat(':')) return bad = true, j;
          j.obj[k] = value();
          if (bad) return j;
        } while (eat(','));
        if (!eat('}')) bad = true;
      }
    } else if (c == '[') {
      ++i;
      j.kind = Json::Arr;
      if (!eat(']')) {
        do {
          j.arr.push_back(value());
          if (bad) return j;
        } while (eat(','));
        if (!eat(']')) bad = true;
      }
    } else if (c == '"') {
      j.kind = Json::Str;
      j.s = string();
    } else if (t.substr(i, 4) == "true") {
      j.kind = Json::Bool, j.b = true, i += 4;
    } else if (t.substr(i, 5) == "false") {
      j.kind = Json::Bool, i += 5;
    } else if (t.substr(i, 4) == "null") {
      i += 4;
    } else {
      const size_t s0 = i;
      while (i < t.size() && (std::isdigit(static_cast<unsigned char>(t[i])) || t[i] == '-' || t[i] == '+' || t[i] == '.' ||
                              t[i] == 'e' || t[i] == 'E'))
        ++i;
      if (i == s0) return bad = true, j;
      j.kind = Json::Num;
      j.n = std::stod(std::string(t.substr(s0, i - s0)));
    }
    --depth;
    return j;
  }
};
}  // namespace

std::optional<ReleaseInfo> ParseLatestRelease(std::string_view json) {
  Reader rd{json};
  const Json root = rd.value();
  if (rd.bad || root.kind != Json::Obj) return std::nullopt;
  for (const char* flag : {"draft", "prerelease"}) {
    const Json* f = root.get(flag);
    if (f && f->kind == Json::Bool && f->b) return std::nullopt;
  }
  ReleaseInfo r;
  r.tag = root.str("tag_name");
  r.page = root.str("html_url");
  if (!ParseVersion(r.tag)) return std::nullopt;
  const Json* assets = root.get("assets");
  if (!assets || assets->kind != Json::Arr) return std::nullopt;
  const std::string want = "pst_forever-" + r.tag + ".zip";
  for (const Json& a : assets->arr) {
    if (a.kind != Json::Obj || a.str("name") != want) continue;
    r.asset_name = want;
    r.asset_url = a.str("browser_download_url");
    const Json* sz = a.get("size");
    if (sz && sz->kind == Json::Num) r.asset_size = static_cast<long long>(sz->n);
    std::string d = a.str("digest");
    if (d.rfind("sha256:", 0) == 0 && d.size() == 7 + 64) {
      d = d.substr(7);
      bool hex = true;
      for (char& c : d) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        hex = hex && std::isxdigit(static_cast<unsigned char>(c));
      }
      if (hex) r.sha256 = d;
    }
    // only GitHub's own download host: never fetch from somewhere a tampered answer names
    if (r.asset_url.rfind("https://github.com/", 0) != 0) return std::nullopt;
    return r;
  }
  return std::nullopt;
}

bool SafeInstallPath(std::string_view rel) {
  if (rel.empty() || rel.size() > 260) return false;
  if (rel[0] == '/' || rel[0] == '\\' || rel.find(':') != std::string_view::npos) return false;
  size_t at = 0;
  while (at <= rel.size()) {  // no ".." part
    const size_t e = rel.find_first_of("/\\", at);
    const std::string_view part = rel.substr(at, e == std::string_view::npos ? std::string_view::npos : e - at);
    if (part == ".." || part == ".") return false;
    if (e == std::string_view::npos) break;
    at = e + 1;
  }
  auto ieq = [](std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t k = 0; k < a.size(); ++k)
      if (std::tolower(static_cast<unsigned char>(a[k])) != std::tolower(static_cast<unsigned char>(b[k]))) return false;
    return true;
  };
  for (const char* top : {"version.dll", "pst_forever.dll", "pst_forever_config.exe"})
    if (ieq(rel, top)) return true;
  auto under = [&](std::string_view dir) {
    return rel.size() > dir.size() + 1 && ieq(rel.substr(0, dir.size()), dir) && (rel[dir.size()] == '/' || rel[dir.size()] == '\\');
  };
  if (under("pst_forever")) return true;
  // override\PF*.* and the two party portraits: files straight in the game's override folder, no sub folders
  return under("override") && rel.substr(9).find_first_of("/\\") == std::string_view::npos;
}

}  // namespace pstf
