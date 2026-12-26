// SPDX-License-Identifier: GPL-2.0-or-later
// Where the game binary is loaded: manifest addresses are offsets from here. Linux only (Torment.exe has a fixed
// place). The unit tests bring their own, which points at a fake game (tests/linux/fake_game.h).
#pragma once
#include <cstdint>

namespace pstf::plat {
uint64_t GameBase();
}
