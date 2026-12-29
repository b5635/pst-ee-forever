// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/ini_doc.h"

#include <cctype>
#include <map>
#include <set>

namespace pstf {
namespace {

std::string_view Trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

std::string Lower(std::string_view s) {
  std::string r(s);
  for (auto& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return r;
}

// Splits into lines, keeping each line's own ending ("\n", "\r\n" or none for the last).
std::vector<std::string_view> Lines(std::string_view text) {
  std::vector<std::string_view> out;
  while (!text.empty()) {
    size_t nl = text.find('\n');
    size_t n = nl == std::string_view::npos ? text.size() : nl + 1;
    out.push_back(text.substr(0, n));
    text.remove_prefix(n);
  }
  return out;
}

std::string_view Body(std::string_view line) {  // without the line ending
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.remove_suffix(1);
  return line;
}

bool IsComment(std::string_view t) { return !t.empty() && (t[0] == ';' || t[0] == '#'); }

std::string_view CommentText(std::string_view t) {
  t.remove_prefix(1);
  return Trim(t);
}

// Keys whose default is 0/1 but which are numbers, not switches.
const std::set<std::string, std::less<>> kNotBool = {
    "lighting.debug",     // debug view 0..8
    "smooth.frame_rate",  // 0 = display refresh rate
    "locks.retry_hours",  // hours
    "hires.cache_mb",     // MB, 0 = auto
    "lighting.highlight_keep",  // percent, 0 = off
    "sound.same_sound_copies",  // copies, 1..3
    "sound.speakers",     // 0 auto .. 6 = 7.1
    "lighting.torch_art",  // 0 auto, 1 original, 2 HD
};

}  // namespace

IniKind ClassifyEntry(std::string_view id, std::string_view default_value) {
  if ((default_value == "0" || default_value == "1") && kNotBool.find(id) == kNotBool.end())
    return IniKind::Bool;
  IniMap probe{{"x", std::string(default_value)}};
  if (IniInt(probe, "x", 0) == IniInt(probe, "x", 1)) return IniKind::Int;
  return IniKind::Text;
}

bool IniValueValid(IniKind kind, std::string_view value) {
  if (kind == IniKind::Bool) return value == "0" || value == "1";
  if (kind == IniKind::Int) {
    IniMap probe{{"x", std::string(Trim(value))}};
    return IniInt(probe, "x", 0) == IniInt(probe, "x", 1);
  }
  return value.find_first_of(";\r\n") == std::string_view::npos;  // ParseIni cuts at ';'
}

std::vector<IniEntry> ParseIniEntries(std::string_view text) {
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF) text.remove_prefix(3);
  std::vector<IniEntry> out;
  std::string section, pending, last_help;
  for (std::string_view raw : Lines(text)) {
    std::string_view t = Trim(Body(raw));
    if (t.empty()) continue;
    if (IsComment(t)) {
      if (section.empty()) continue;  // the file's header comment
      if (!pending.empty()) pending += ' ';
      pending += std::string(CommentText(t));
      continue;
    }
    if (t.front() == '[') {
      size_t end = t.find(']');
      section = Lower(Trim(t.substr(1, end == std::string_view::npos ? t.size() - 1 : end - 1)));
      pending.clear();
      last_help.clear();
      continue;
    }
    size_t eq = t.find('=');
    if (eq == std::string_view::npos) continue;
    std::string_view value = t.substr(eq + 1);
    size_t cmt = value.find(';');
    if (cmt != std::string_view::npos) value = value.substr(0, cmt);
    IniEntry e;
    e.section = section;
    e.key = Lower(Trim(t.substr(0, eq)));
    e.value = std::string(Trim(value));
    if (!pending.empty()) last_help = pending;
    pending.clear();
    e.help = last_help;
    e.kind = ClassifyEntry(e.Id(), e.value);
    out.push_back(std::move(e));
  }
  return out;
}

// Keys a build removed: an upgrade drops them instead of keeping them at the end of the file.
static const std::set<std::string, std::less<>> kRetiredKeys = {
    "dialogue.roll_sounds",  // the roll sounds come with the rolls
    "locks.roll_sounds",
    "tbc.save_sound_ms",     // the save sound plays as the banner appears
    "lighting.haze", "lighting.haze_strength", "lighting.ground_fog", "lighting.ground_fog_strength",  // [atmosphere] now, before any release
    "sound.cast_chants_party",  // the main characters never chant: a hard rule
};
// Defaults a build changed: a value still at the old default was never picked by the player, so it takes the
// new one without asking: only for values that must not stay. Any other changed recommendation is offered to the
// player instead (rec_changes.cpp). {id, old default}. This runs at every start, so never a switch (0/1) here: the player could not keep it there.
static const std::pair<const char*, const char*> kOldDefaults[] = {
    {"cinematic.flash_strength", "70"},
    {"hires.cache_mb", "6144"},  // 0.2.7: auto (6 GB closed the game on 16 GB PCs with integrated graphics)
};

// Keys that ask the player something once, on a fresh install only: an ini that is already there (a player who had the
// mod before) gets them answered, with this value. A fresh install has no ini, so the template's default is used.
static const std::pair<const char*, const char*> kAnsweredForOldIni[] = {
    {"menu.start_choice", "0"},  // the start choice window (core/start_choice.h)
};

IniMap UpgradeValues(IniMap values, std::string_view tmpl) {
  if (!values.empty() && !tmpl.empty()) {
    const IniMap shipped = ParseIni(tmpl);
    for (const auto& [id, answered] : kAnsweredForOldIni)
      if (shipped.count(id)) values.emplace(id, answered);  // a value already there stays
  }
  for (auto it = values.begin(); it != values.end();)
    it = kRetiredKeys.count(it->first) ? values.erase(it) : std::next(it);
  for (const auto& [id, old] : kOldDefaults) {
    auto it = values.find(id);
    if (it != values.end() && it->second == old) values.erase(it);  // the template's value is used
  }
  return values;
}

std::string IniForBuild(std::string_view tmpl, std::string_view user) {
  if (user.empty()) return std::string(tmpl);
  return MergeIni(tmpl, UpgradeValues(ParseIni(user), tmpl));
}

std::string MergeIni(std::string_view tmpl, const IniMap& values) {
  std::string out;
  std::set<std::string> used;
  std::string section;
  std::string eol = "\n";
  for (std::string_view raw : Lines(tmpl)) {
    std::string_view body = Body(raw);
    if (body.size() < raw.size()) eol = std::string(raw.substr(body.size()));
    std::string_view t = Trim(body);
    if (!t.empty() && t.front() == '[') {
      size_t end = t.find(']');
      section = Lower(Trim(t.substr(1, end == std::string_view::npos ? t.size() - 1 : end - 1)));
    } else if (!t.empty() && !IsComment(t)) {
      size_t eq = body.find('=');
      if (eq != std::string_view::npos) {
        std::string id = section + "." + Lower(Trim(body.substr(0, eq)));
        auto it = values.find(id);
        if (it != values.end()) {
          used.insert(id);
          std::string_view rest = body.substr(eq + 1);
          size_t cmt = rest.find(';');
          std::string_view tail;
          if (cmt != std::string_view::npos) {  // keep an inline comment and the spaces before it
            size_t s = cmt;
            while (s > 0 && std::isspace(static_cast<unsigned char>(rest[s - 1]))) --s;
            tail = rest.substr(s);
          }
          out.append(body.substr(0, eq + 1));
          out += it->second;
          out.append(tail);
          out.append(raw.substr(body.size()));
          continue;
        }
      }
    }
    out.append(raw);
  }
  // Keys the template does not know (an older or newer build's, or the user's own): kept.
  std::map<std::string, std::vector<std::pair<std::string, std::string>>> extra;
  for (const auto& [id, v] : values) {
    if (used.count(id)) continue;
    size_t dot = id.find('.');
    extra[id.substr(0, dot)].push_back({dot == std::string::npos ? id : id.substr(dot + 1), v});
  }
  if (!extra.empty()) {
    if (!out.empty() && out.back() != '\n') out += eol;
    for (const auto& [sec, kv] : extra) {
      out += eol + "[" + sec + "]" + eol + "; kept from the previous pst_forever.ini (not in this build)" + eol;
      for (const auto& [k, v] : kv) out += k + "=" + v + eol;
    }
  }
  return out;
}

std::string SectionTitle(std::string_view section) {
  static const std::map<std::string, std::string, std::less<>> titles = {
      {"voice", "Voice"},          {"tbc", "Turn-based combat"},  {"smooth", "Smooth motion"},
      {"dev", "Developer"},        {"lighting", "Lighting"},      {"gore", "Gore"},
      {"party", "Bigger party"}, {"rolls", "Roll panel"},       {"dialogue", "Dialogue rolls"},
      {"locks", "Lock rolls"},         {"menu", "Main menu"},  {"sound", "Sound"},
      {"mp", "Multiplayer"},       {"atmosphere", "Air and weather"}, {"gameplay", "Gameplay"},
  };
  auto it = titles.find(section);
  if (it != titles.end()) return it->second;
  std::string s(section);
  if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
  return s;
}

namespace {

// SetPrivateProfileString('S','K','V'): the three quoted arguments, or false.
bool ParseProfileLine(std::string_view line, std::string_view args[3], size_t* value_begin,
                      size_t* value_end) {
  static constexpr std::string_view kFn = "SetPrivateProfileString(";
  size_t p = line.find(kFn);
  if (p == std::string_view::npos) return false;
  p += kFn.size();
  for (int i = 0; i < 3; ++i) {
    while (p < line.size() && (line[p] == ' ' || line[p] == ',')) ++p;
    if (p >= line.size() || (line[p] != '\'' && line[p] != '"')) return false;
    const char q = line[p++];
    size_t e = line.find(q, p);
    if (e == std::string_view::npos) return false;
    args[i] = line.substr(p, e - p);
    if (i == 2) {
      *value_begin = p;
      *value_end = e;
    }
    p = e + 1;
  }
  return true;
}

bool SameName(std::string_view a, std::string_view b) { return Lower(a) == Lower(b); }

}  // namespace

std::string LuaProfileGet(std::string_view text, std::string_view section, std::string_view key,
                          std::string_view fallback) {
  std::string found(fallback);
  for (std::string_view raw : Lines(text)) {
    std::string_view a[3];
    size_t b, e;
    if (ParseProfileLine(Body(raw), a, &b, &e) && SameName(a[0], section) && SameName(a[1], key))
      found = std::string(a[2]);  // the engine applies them in order: the last one wins
  }
  return found;
}

std::string LuaProfileSet(std::string_view text, std::string_view section, std::string_view key,
                          std::string_view value) {
  std::string out;
  bool done = false;
  std::string eol = "\n";
  for (std::string_view raw : Lines(text)) {
    std::string_view body = Body(raw);
    if (body.size() < raw.size()) eol = std::string(raw.substr(body.size()));
    std::string_view a[3];
    size_t b, e;
    if (ParseProfileLine(body, a, &b, &e) && SameName(a[0], section) && SameName(a[1], key)) {
      out.append(body.substr(0, b));
      out.append(value);
      out.append(raw.substr(e));
      done = true;
      continue;
    }
    out.append(raw);
  }
  if (!done) {
    if (!out.empty() && out.back() != '\n') out += eol;
    out += "SetPrivateProfileString('" + std::string(section) + "','" + std::string(key) + "','" +
           std::string(value) + "')" + eol;
  }
  return out;
}

const std::vector<KeyBinding>& RecommendedKeymap() {
  // Defaults from BGEE.LUA `keybindings` (PST:EE 3.2.2); arrows = SDL scancode | 1<<30.
  static const std::vector<KeyBinding> k = {
      {"Keymap Miscellaneous", "Scroll Up", 'w', 1073741906, "camera up (was the Up arrow)"},
      {"Keymap Miscellaneous", "Scroll Left", 'a', 1073741904, "camera left (was the Left arrow)"},
      {"Keymap Miscellaneous", "Scroll Down", 's', 1073741905, "camera down (was the Down arrow)"},
      {"Keymap Miscellaneous", "Scroll Right", 'd', 1073741903, "camera right (was the Right arrow)"},
      {"Keymap Page", "Mage Spells", 'b', 'w', "spell Book (was W)"},
      {"Keymap Page", "Character Stats", 'r', 's', "character Record (was S)"},
      {"Keymap Action", "Attack", 'f', 'a', "Fight (was A)"},
      {"Keymap Miscellaneous", "Toggle Always Run", 'z', 'r', "(was R)"},
  };
  return k;
}

std::string ApplyKeymap(std::string_view lua, const std::vector<KeyBinding>& keys,
                        std::vector<std::string>* cleared) {
  std::set<std::string> ours, codes;
  for (const KeyBinding& b : keys) {
    ours.insert(Lower(b.section) + "/" + Lower(b.key));
    codes.insert(std::to_string(b.code));
  }
  std::string out(lua);
  std::vector<std::pair<std::string, std::string>> to_clear;
  for (std::string_view raw : Lines(lua)) {
    std::string_view a[3];
    size_t vb, ve;
    if (!ParseProfileLine(Body(raw), a, &vb, &ve)) continue;
    if (Lower(a[0]).rfind("keymap ", 0) != 0) continue;
    if (ours.count(Lower(a[0]) + "/" + Lower(a[1])) || !codes.count(std::string(Trim(a[2])))) continue;
    to_clear.emplace_back(std::string(a[0]), std::string(a[1]));
  }
  for (const auto& [s, k] : to_clear) {
    out = LuaProfileSet(out, s, k, "0");
    if (cleared) cleared->push_back(s + "/" + k);
  }
  for (const KeyBinding& b : keys) out = LuaProfileSet(out, b.section, b.key, std::to_string(b.code));
  return out;
}

bool KeymapApplied(std::string_view lua, const std::vector<KeyBinding>& keys) {
  for (const KeyBinding& b : keys)
    if (LuaProfileGet(lua, b.section, b.key, std::to_string(b.engine_default)) != std::to_string(b.code))
      return false;
  return true;
}

}  // namespace pstf
