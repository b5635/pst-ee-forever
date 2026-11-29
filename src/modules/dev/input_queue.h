// SPDX-License-Identifier: GPL-2.0-or-later
// Test input script: real mouse/key events queued for the engine's own SDL event loop (engine/input.*).
// Pure (no engine): a script string becomes timed events; one event is pushed per main-loop iteration, so the
// engine sees a button press and its release in different frames, as with a real hand.
//
// Script (Lua PSTF_Input): commands separated by ';'
//   move X Y        mouse to engine screen px (the UI / PSTF_CursorWorld space)
//   world X Y       mouse to the screen point of world (area) px X Y, converted when it is pushed
//   down B / up B   button B (1 left, 2 middle, 3 right) at the last mouse point
//   click B [N]     down + up (N = the SDL click count: 2 = double click)
//   key K [M]       key down + up; K = SDL keycode number, one character, or a name (KeyCode below);
//                   M = modifier mask (SDL KMOD: 1 shift, 0x40 ctrl, 0x100 alt)
//   kdown K / kup K key down / up alone (hold Ctrl: kdown lctrl; key s; kup lctrl)
//   wait MS         nothing for MS milliseconds
#pragma once
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>

namespace pstf::dev {

struct InputEvent {
  enum Kind { Move, World, Down, Up, KeyDown, KeyUp, Wait } kind = Wait;
  int a = 0, b = 0;  // x, y | button, clicks | keycode, mod | ms
};

// SDL2 keycodes for the names a script may use; -1 unknown.
inline int KeyCode(const std::string& k) {
  if (k.empty()) return -1;
  if (std::isdigit(static_cast<unsigned char>(k[0])) && k.size() > 1) return std::atoi(k.c_str());
  if (k.size() == 1) return std::tolower(static_cast<unsigned char>(k[0]));
  struct N { const char* n; int c; };
  static const N names[] = {
      {"return", 13}, {"enter", 13}, {"escape", 27}, {"esc", 27}, {"space", 32}, {"tab", 9}, {"backspace", 8},
      {"right", 0x4000004F}, {"left", 0x40000050}, {"down", 0x40000051}, {"up", 0x40000052},
      {"pageup", 0x4000004B}, {"pagedown", 0x4000004E}, {"home", 0x4000004A}, {"end", 0x4000004D},
      {"insert", 0x40000049}, {"delete", 127},
      {"lctrl", 0x400000E0}, {"lshift", 0x400000E1}, {"lalt", 0x400000E2},
      {"rctrl", 0x400000E4}, {"rshift", 0x400000E5}, {"ralt", 0x400000E6}};
  for (const N& n : names)
    if (k == n.n) return n.c;
  if ((k[0] == 'f' || k[0] == 'F') && k.size() <= 3) {
    const int f = std::atoi(k.c_str() + 1);
    if (f >= 1 && f <= 12) return 0x4000003A + f - 1;
  }
  return -1;
}

// SDL scancode of a keycode (letters, digits, the named keys); 0 when there is none to give.
inline int ScanCode(int key) {
  if (key >= 'a' && key <= 'z') return 4 + key - 'a';
  if (key >= '1' && key <= '9') return 30 + key - '1';
  if (key == '0') return 39;
  switch (key) {
    case 13: return 40;
    case 27: return 41;
    case 8: return 42;
    case 9: return 43;
    case 32: return 44;
    case 127: return 76;
    default: break;
  }
  if (key & 0x40000000) return key & 0xFFFF;  // SDLK_SCANCODE_MASK keys: keycode = scancode | mask
  return 0;
}

// Parses a script; false (and *err) on the first bad command, nothing appended then.
inline bool ParseInput(const std::string& script, std::deque<InputEvent>* out, std::string* err) {
  std::deque<InputEvent> evs;
  size_t i = 0;
  while (i <= script.size()) {
    size_t j = script.find(';', i);
    if (j == std::string::npos) j = script.size();
    std::string cmd = script.substr(i, j - i);
    i = j + 1;
    char w[16] = {}, p1[24] = {}, p2[24] = {};
    const int n = std::sscanf(cmd.c_str(), " %15s %23s %23s", w, p1, p2);
    if (n <= 0) continue;
    auto num = [](const char* s) { return static_cast<int>(std::strtol(s, nullptr, 0)); };
    const std::string c = w;
    auto bad = [&](const char* why) {
      if (err) *err = "'" + cmd + "': " + why;
      return false;
    };
    if (c == "move" || c == "world") {
      if (n < 3) return bad("needs X Y");
      evs.push_back({c == "move" ? InputEvent::Move : InputEvent::World, num(p1), num(p2)});
    } else if (c == "down" || c == "up") {
      const int b = n >= 2 ? num(p1) : 1;
      if (b < 1 || b > 3) return bad("button 1..3");
      evs.push_back({c == "down" ? InputEvent::Down : InputEvent::Up, b, 1});
    } else if (c == "click") {
      const int b = n >= 2 ? num(p1) : 1, clicks = n >= 3 ? num(p2) : 1;
      if (b < 1 || b > 3) return bad("button 1..3");
      for (int k = 1; k <= (clicks >= 2 ? 2 : 1); ++k) {
        evs.push_back({InputEvent::Down, b, k});
        evs.push_back({InputEvent::Up, b, k});
      }
    } else if (c == "key" || c == "kdown" || c == "kup") {
      if (n < 2) return bad("needs a key");
      const int k = KeyCode(p1);
      if (k < 0) return bad("unknown key");
      const int mod = n >= 3 ? num(p2) : 0;
      if (c != "kup") evs.push_back({InputEvent::KeyDown, k, mod});
      if (c != "kdown") evs.push_back({InputEvent::KeyUp, k, mod});
    } else if (c == "wait") {
      if (n < 2 || num(p1) < 0) return bad("needs MS");
      evs.push_back({InputEvent::Wait, num(p1), 0});
    } else {
      return bad("unknown command");
    }
  }
  if (out) out->insert(out->end(), evs.begin(), evs.end());
  return true;
}

// One event per call (per main-loop iteration); a Wait holds the queue until its time is up.
struct InputQueue {
  std::deque<InputEvent> q;
  uint64_t hold_until = 0;
  bool Next(uint64_t now_ms, InputEvent* ev) {
    while (!q.empty()) {
      if (now_ms < hold_until) return false;
      InputEvent e = q.front();
      q.pop_front();
      if (e.kind == InputEvent::Wait) {
        hold_until = now_ms + static_cast<uint64_t>(e.a);
        continue;
      }
      *ev = e;
      return true;
    }
    return false;
  }
  size_t Pending(uint64_t now_ms) const { return q.size() + (now_ms < hold_until ? 1 : 0); }
};

}  // namespace pstf::dev
