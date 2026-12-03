// SPDX-License-Identifier: GPL-2.0-or-later
// 8-member party: pure rules (no engine access), unit-tested in tests/unit/test_party_rules.cpp.
//
// ExtendPlayerSeries: dialogue action text that lists the party one by one (FullHeal(Player1) ..
// FullHeal(Player6)) skips members 7 and 8: PST has no Player7/Player8 objects. A line naming only
// Player6 is copied for each extra member when the same text has a line of the same shape naming only
// Player5 (the "Player5 twin" rule from SadoEE's big party, https://github.com/sad0/SadoEE, MIT,
// (c) 2026 sad0). The copies name the member by script name ("Grace"), which the engine's script
// parser already resolves.
//
// SanitizeParty: the save guard. Before CInfGame::Marshal writes the party, the join order must hold
// each member of the portrait slots exactly once (SadoEE saw N+1 entries written over party[0]'s CRE
// when they went out of step).
#pragma once
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

namespace pstf::party {

namespace detail {

inline bool IsWordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// Position of "Player<n>" (any case) as a whole word at or after `from`, or npos.
inline size_t FindPlayer(const std::string& s, int n, size_t from = 0) {
  static const char kWord[] = "player";
  for (size_t i = from; i + 7 <= s.size(); ++i) {
    bool ok = true;
    for (int k = 0; k < 6 && ok; ++k) ok = std::tolower(static_cast<unsigned char>(s[i + k])) == kWord[k];
    if (!ok || s[i + 6] != static_cast<char>('0' + n)) continue;
    if (i > 0 && IsWordChar(s[i - 1])) continue;
    if (i + 7 < s.size() && IsWordChar(s[i + 7])) continue;  // Player6Fill is another object
    return i;
  }
  return std::string::npos;
}

// True when the line names Player<n> and no other Player1..6.
inline bool NamesOnly(const std::string& line, int n) {
  if (FindPlayer(line, n) == std::string::npos) return false;
  for (int k = 1; k <= 6; ++k)
    if (k != n && FindPlayer(line, k) != std::string::npos) return false;
  return true;
}

// The line with every Player1..6 written PlayerX, spaces/tabs trimmed, lower case: lines of one series
// compare equal.
inline std::string Shape(const std::string& line) {
  std::string s = line;
  for (int k = 1; k <= 6; ++k)
    for (size_t p = FindPlayer(s, k); p != std::string::npos; p = FindPlayer(s, k, p + 7)) s[p + 6] = 'X';
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
  s = s.substr(a, b - a);
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));  // the parser ignores case
  return s;
}

}  // namespace detail

// `extra`: script names of the members past the 6th, in slot order (empty names are skipped).
// Returns the text with the copies inserted right after each Player6 line, with that line's ending;
// *added = copies made. The text comes back unchanged when nothing applies.
inline std::string ExtendPlayerSeries(const std::string& text, const std::vector<std::string>& extra,
                                      int* added = nullptr) {
  if (added) *added = 0;
  std::vector<std::string> names;
  for (const auto& n : extra)
    if (!n.empty()) names.push_back(n);
  if (names.empty() || detail::FindPlayer(text, 6) == std::string::npos) return text;
  // Split keeping each line's ending ("\r\n", "\n" or none).
  std::vector<std::pair<std::string, std::string>> lines;
  for (size_t i = 0; i < text.size();) {
    size_t e = text.find('\n', i);
    size_t end = e == std::string::npos ? text.size() : e;
    size_t body = end > i && text[end - 1] == '\r' ? end - 1 : end;
    lines.push_back({text.substr(i, body - i), text.substr(body, (e == std::string::npos ? end : e + 1) - body)});
    i = e == std::string::npos ? text.size() : e + 1;
  }
  std::vector<std::string> twins;  // shapes of the Player5-only lines
  for (const auto& l : lines)
    if (detail::NamesOnly(l.first, 5)) twins.push_back(detail::Shape(l.first));
  std::string out;
  int n_added = 0;
  for (const auto& l : lines) {
    out += l.first;
    out += l.second;
    if (!detail::NamesOnly(l.first, 6)) continue;
    const std::string shape = detail::Shape(l.first);
    bool twin = false;
    for (const auto& t : twins) twin = twin || t == shape;
    if (!twin) continue;
    const std::string eol = l.second.empty() ? "\r\n" : l.second;
    if (l.second.empty()) out += eol;
    for (size_t k = 0; k < names.size(); ++k) {
      std::string copy = l.first;
      for (size_t p = detail::FindPlayer(copy, 6); p != std::string::npos; p = detail::FindPlayer(copy, 6)) {
        copy.replace(p, 7, "\"" + names[k] + "\"");
      }
      out += copy;
      if (k + 1 < names.size() || !l.second.empty()) out += eol;
      ++n_added;
    }
  }
  if (added) *added = n_added;
  return n_added ? out : text;
}

// The save guard. fixed[max] = portrait slots, order[max] = join order, *count = members.
// Afterwards: fixed holds each id once (later duplicates -1); order[0..count) = every fixed member once,
// keeping the old order for the members it had and adding the missing ones in portrait-slot order;
// order[count..max) = -1. Returns true when anything changed.
inline bool SanitizeParty(int32_t* fixed, int32_t* order, int16_t* count, int max) {
  bool changed = false;
  std::vector<int32_t> members;
  for (int i = 0; i < max; ++i) {
    if (fixed[i] == -1) continue;
    bool dup = false;
    for (int32_t m : members) dup = dup || m == fixed[i];
    if (dup) {
      fixed[i] = -1;
      changed = true;
    } else {
      members.push_back(fixed[i]);
    }
  }
  std::vector<int32_t> next;
  auto has = [](const std::vector<int32_t>& v, int32_t id) {
    for (int32_t x : v)
      if (x == id) return true;
    return false;
  };
  const int n = *count < 0 ? 0 : (*count > max ? max : *count);
  for (int i = 0; i < n; ++i)
    if (order[i] != -1 && has(members, order[i]) && !has(next, order[i])) next.push_back(order[i]);
  for (int32_t m : members)
    if (!has(next, m)) next.push_back(m);
  for (int i = 0; i < max; ++i) {
    const int32_t v = i < static_cast<int>(next.size()) ? next[i] : -1;
    if (order[i] != v) {
      order[i] = v;
      changed = true;
    }
  }
  if (*count != static_cast<int16_t>(next.size())) {
    *count = static_cast<int16_t>(next.size());
    changed = true;
  }
  return changed;
}

}  // namespace pstf::party
