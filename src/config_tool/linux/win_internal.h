// SPDX-License-Identifier: GPL-2.0-or-later
// Behind the handles of include/windows.h: what win_window.cpp and gdiplus_cairo.cpp share.
#pragma once
#include <windows.h>

#include <string>

struct _cairo_surface;

struct GdiObj {
  enum Kind { Font, Brush, Bitmap, Icon, Cursor } kind;
  int px = 0;                         // Font: height
  COLORREF color = 0;                 // Brush
  _cairo_surface* surface = nullptr;  // Bitmap, Icon (ARGB32)
  uint8_t* dib = nullptr;             // Bitmap made by CreateDIBSection: its rows, bottom one first
  unsigned shape = 0;                 // Cursor: X cursor font
};
struct DcObj {
  WndObj* wnd = nullptr;       // a window's: drawing goes into its picture, shown when the DC is given back
  GdiObj* bitmap = nullptr;    // a memory DC's
  COLORREF text = 0, back = 0xFFFFFF;
  RECT drawn{0, 0, 0, 0};      // a window's: what to show
};

namespace pstf::wincompat {
_cairo_surface* SurfaceOf(HDC dc);  // where it draws, null = nowhere
std::string Utf8(const wchar_t* s, int n = -1);
std::wstring Wide(const std::string& s);
}  // namespace pstf::wincompat
