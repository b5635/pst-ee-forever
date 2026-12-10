// SPDX-License-Identifier: GPL-2.0-or-later
// Where the engine puts the sound listener, and which visibility-map cells it reads to decide.
// CGameArea::SetListenPosition (lin 1B0E90 / win 1401A0490, called every frame from CInfinity::AIUpdate): the
// listener goes to the centre of the view if the cell there, or any cell on the centre row or the centre column of
// the view, is explored; otherwise to (-1, -1). The view is CInfinity's position (area+0x638/+0x63C) plus half its
// rectangle (area+0x650..+0x65C, screen pixels, zoom not counted). Cells are 32 x 32 px; the index is
// width * row + column in a 16-bit signed number, negative ones are skipped.
// The engine never checks the index against the map's size: when the view reaches past the bottom of the area (the
// map screen's view, or a zoomed-in view at the bottom edge) and the centre cells are unexplored, it reads past the
// end of the visibility map and crashes when that memory is not mapped (Nexus report 2026-12-10: AR0208, row 113 of
// 111). Bounded = cells past the end of the map count as unexplored, everything else as the engine does it.
#pragma once
#include <cstdint>

namespace pstf::sound {

struct ListenView {
  int32_t view_x = 0, view_y = 0;  // CInfinity view position, area px
  int32_t rect_w = 0, rect_h = 0;  // view rectangle, right - left / bottom - top
  int32_t vis_w = 0, vis_h = 0;    // visibility map in cells (area+0xB90 / +0xB92)
};

struct ListenResult {
  int32_t x = -1, y = -1;   // listener position (-1, -1: nothing explored on the cross)
  int32_t past_end = 0;     // cells read past the end of the visibility map before the answer was found
  int32_t last_index = -1;  // the largest index read
};

constexpr int kListenCell = 32;  // CVisibilityMap::SQUARE_SIZEX/Y (rdata 140639772/3)

// explored(index) -> the cell's EXPLORED_FLAG. bounded: never calls it for index >= vis_w * vis_h.
template <class Explored>
ListenResult ListenScan(const ListenView& v, Explored explored, bool bounded) {
  ListenResult r;
  const int64_t size = static_cast<int64_t>(v.vis_w) * v.vis_h;
  const int16_t w = static_cast<int16_t>(v.vis_w);
  const int32_t cx = v.view_x + v.rect_w / 2, cy = v.view_y + v.rect_h / 2;
  const int16_t col0 = static_cast<int16_t>(cx / kListenCell);
  auto hit = [&](int32_t raw) {
    const int16_t idx = static_cast<int16_t>(raw);
    if (idx < 0) return false;
    if (idx > r.last_index) r.last_index = idx;
    if (idx >= size) {
      ++r.past_end;
      if (bounded) return false;
    }
    return explored(static_cast<uint16_t>(idx));
  };
  bool found = hit(w * (cy / kListenCell) + col0);
  const uint8_t cols = static_cast<uint8_t>(v.rect_w / kListenCell);
  for (int i = 0, x = v.view_x + kListenCell / 2; !found && i < cols; ++i, x += kListenCell)
    found = hit(w * (cy / kListenCell) + x / kListenCell);
  const uint8_t rows = static_cast<uint8_t>(v.rect_h / kListenCell);
  for (int i = 0, y = v.view_y + kListenCell / 2; !found && i < rows; ++i, y += kListenCell)
    found = hit(col0 + w * (y / kListenCell));
  if (found) {
    r.x = cx;
    r.y = cy;
  }
  return r;
}

}  // namespace pstf::sound
