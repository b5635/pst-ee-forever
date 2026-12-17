// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: is the mouse on the interface? The engine asks uiIsPointOverMenu before it picks a creature, clicks the
// ground or zooms, and that takes every enabled menu item for solid, also the ones that ignore events (our damage
// numbers, the health bar of the hover card). Evidence: src/engine/symbols.h ("mouse over the interface").
#pragma once

namespace pstf::engine {

// Items whose `enabled` says `not pstfThru and ..` let the mouse through from now on. False: bytes differ.
bool InstallClickThrough();
// The mouse is on a menu item (one that lets it through does not count). False when it cannot be told.
bool CursorOverUi(bool* plain = nullptr);
bool PointOverUi(int x, int y, bool* plain = nullptr);  // the same for a UI point; plain = as the engine alone counts

// Infinity_SetArea for an item that has boundingPoints: the engine moves only the rectangle and the click shape stays
// behind, so the item no longer takes clicks. This moves both. False: no item of that name, or bytes differ.
bool MoveUiItem(const char* name, int x, int y, int w, int h);
bool MoveUiItemAvailable();

}  // namespace pstf::engine
