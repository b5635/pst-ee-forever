// SPDX-License-Identifier: GPL-2.0-or-later
// Key numbers (pure). The ini holds Windows virtual-key codes; SDL's keyboard state goes by scan code.
#pragma once
#include <array>

namespace pstf {

// The SDL scan codes of a Windows virtual-key code: {0, 0} = none; two for a key there is on both sides.
constexpr std::array<int, 2> ScanCodesOfVk(int vk) {
  if (vk >= 'A' && vk <= 'Z') return {4 + vk - 'A', 0};
  if (vk >= '1' && vk <= '9') return {30 + vk - '1', 0};
  if (vk >= 0x70 && vk <= 0x7B) return {58 + vk - 0x70, 0};  // F1..F12
  if (vk >= 0x61 && vk <= 0x69) return {89 + vk - 0x61, 0};  // number pad 1..9
  switch (vk) {
    case '0': return {39, 0};
    case 0x60: return {98, 0};    // number pad 0
    case 0x08: return {42, 0};    // backspace
    case 0x09: return {43, 0};    // tab
    case 0x0D: return {40, 88};   // enter
    case 0x10: return {225, 229};  // shift
    case 0x11: return {224, 228};  // ctrl
    case 0x12: return {226, 230};  // alt
    case 0x13: return {72, 0};    // pause
    case 0x14: return {57, 0};    // caps lock
    case 0x1B: return {41, 0};    // escape
    case 0x20: return {44, 0};    // space
    case 0x21: return {75, 0};    // page up
    case 0x22: return {78, 0};    // page down
    case 0x23: return {77, 0};    // end
    case 0x24: return {74, 0};    // home
    case 0x25: return {80, 0};    // left, up, right, down
    case 0x26: return {82, 0};
    case 0x27: return {79, 0};
    case 0x28: return {81, 0};
    case 0x2D: return {73, 0};    // insert
    case 0x2E: return {76, 0};    // delete
    case 0xBA: return {51, 0};    // ;
    case 0xBB: return {46, 0};    // =
    case 0xBC: return {54, 0};    // ,
    case 0xBD: return {45, 0};    // -
    case 0xBE: return {55, 0};    // .
    case 0xBF: return {56, 0};    // /
    case 0xC0: return {53, 0};    // `
    case 0xDB: return {47, 0};    // [
    case 0xDC: return {49, 0};    // backslash
    case 0xDD: return {48, 0};    // ]
    case 0xDE: return {52, 0};    // '
    default: return {0, 0};
  }
}

}  // namespace pstf
