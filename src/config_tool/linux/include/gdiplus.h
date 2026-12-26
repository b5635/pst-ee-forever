// SPDX-License-Identifier: GPL-2.0-or-later
// The part of GDI+ the options window draws with, on Cairo and Pango (../gdiplus_cairo.cpp).
#pragma once
#include <windows.h>

#include <memory>
#include <string>
#include <vector>

struct _cairo;
struct _cairo_surface;
struct _PangoFontDescription;

namespace Gdiplus {

using REAL = float;
using GraphicsState = unsigned;
enum SmoothingMode { SmoothingModeAntiAlias };
enum TextRenderingHint { TextRenderingHintClearTypeGridFit };
enum PixelOffsetMode { PixelOffsetModeHalf };
enum InterpolationMode { InterpolationModeBilinear, InterpolationModeNearestNeighbor, InterpolationModeHighQualityBicubic };
enum CombineMode { CombineModeReplace, CombineModeIntersect };
enum Unit { UnitPixel };
enum LinearGradientMode { LinearGradientModeHorizontal, LinearGradientModeVertical };
enum WrapMode { WrapModeTileFlipXY };
enum FontStyle { FontStyleRegular = 0, FontStyleBold = 1 };
enum StringAlignment { StringAlignmentNear, StringAlignmentCenter, StringAlignmentFar };
enum StringFormatFlags { StringFormatFlagsNoWrap = 0x1000, StringFormatFlagsLineLimit = 0x2000, StringFormatFlagsNoClip = 0x4000 };
enum StringTrimming { StringTrimmingWord, StringTrimmingEllipsisCharacter, StringTrimmingEllipsisWord };
enum PixelFormat { PixelFormat32bppARGB, PixelFormat32bppPARGB };

struct Color {
  Color(BYTE a, BYTE r, BYTE g, BYTE b) : a(a), r(r), g(g), b(b) {}
  BYTE a, r, g, b;
};
struct RectF {
  RectF() = default;
  RectF(REAL x, REAL y, REAL w, REAL h) : X(x), Y(y), Width(w), Height(h) {}
  REAL GetRight() const { return X + Width; }
  REAL GetBottom() const { return Y + Height; }
  bool Contains(REAL x, REAL y) const { return x >= X && x < X + Width && y >= Y && y < Y + Height; }
  REAL X = 0, Y = 0, Width = 0, Height = 0;
};
struct Rect {
  Rect(int x, int y, int w, int h) : X(x), Y(y), Width(w), Height(h) {}
  int X, Y, Width, Height;
};

class Bitmap {
 public:
  Bitmap(int w, int h, PixelFormat = PixelFormat32bppPARGB);
  Bitmap(int w, int h, const uint8_t* rgba);  // a copy, colours not multiplied by alpha
  explicit Bitmap(_cairo_surface* take);
  ~Bitmap();
  Bitmap(const Bitmap&) = delete;
  Bitmap& operator=(const Bitmap&) = delete;
  static Bitmap* FromHICON(HICON icon);
  UINT GetWidth() const;
  UINT GetHeight() const;
  uint32_t* Lock(int* stride);  // 0xAARRGGBB multiplied by alpha, stride in pixels; Unlock when written
  void Unlock();
  _cairo_surface* surface;
};
class ImageAttributes {
 public:
  void SetWrapMode(WrapMode) {}  // edges never blend with nothing here
};
class SolidBrush {
 public:
  explicit SolidBrush(const Color& c) : color(c) {}
  Color color;
};
class LinearGradientBrush {
 public:
  LinearGradientBrush(const RectF& r, const Color& a, const Color& b, LinearGradientMode m) : rect(r), from(a), to(b), mode(m) {}
  RectF rect;
  Color from, to;
  LinearGradientMode mode;
};
class Pen {
 public:
  Pen(const Color& c, REAL w) : color(c), width(w) {}
  Color color;
  REAL width;
};
class GraphicsPath {
 public:
  void AddArc(REAL x, REAL y, REAL w, REAL h, REAL start, REAL sweep) { arcs.push_back({x, y, w, h, start, sweep}); }
  void CloseFigure() { closed = true; }
  struct Arc { REAL x, y, w, h, start, sweep; };
  std::vector<Arc> arcs;
  bool closed = false;
};
class FontFamily {
 public:
  explicit FontFamily(const wchar_t* name);
  std::string names;
};
class Font {
 public:
  Font(const FontFamily* fam, REAL px, int style, Unit);
  ~Font();
  _PangoFontDescription* desc;
};
class StringFormat {
 public:
  static const StringFormat& GenericTypographic();
  void SetFormatFlags(int f) { flags = f; }
  void SetTrimming(StringTrimming t) { trimming = t; }
  void SetAlignment(StringAlignment a) { align = a; }
  void SetLineAlignment(StringAlignment a) { valign = a; }
  int flags = 0;
  StringTrimming trimming = StringTrimmingWord;
  StringAlignment align = StringAlignmentNear, valign = StringAlignmentNear;
};
class Graphics {
 public:
  explicit Graphics(Bitmap* b);
  explicit Graphics(HDC dc);
  ~Graphics();
  Graphics(const Graphics&) = delete;
  Graphics& operator=(const Graphics&) = delete;
  void SetSmoothingMode(SmoothingMode) {}
  void SetTextRenderingHint(TextRenderingHint) {}
  void SetPixelOffsetMode(PixelOffsetMode) {}  // Cairo's pixels start at whole coordinates anyway
  void SetInterpolationMode(InterpolationMode m) { interpolation_ = m; }
  GraphicsState Save();
  void Restore(GraphicsState s);
  void SetClip(const RectF& r, CombineMode m = CombineModeReplace);
  void SetClip(const Rect& r, CombineMode m = CombineModeReplace);
  void SetClip(const GraphicsPath* p, CombineMode m = CombineModeReplace);
  void ResetClip();
  void GetClipBounds(RectF* r);
  void FillRectangle(const SolidBrush* b, const RectF& r);
  void FillRectangle(const LinearGradientBrush* b, const RectF& r);
  void FillRectangle(const SolidBrush* b, REAL x, REAL y, REAL w, REAL h) { FillRectangle(b, RectF(x, y, w, h)); }
  void FillRectangle(const SolidBrush* b, int x, int y, int w, int h) { FillRectangle(b, static_cast<REAL>(x), static_cast<REAL>(y), static_cast<REAL>(w), static_cast<REAL>(h)); }
  void FillEllipse(const SolidBrush* b, REAL x, REAL y, REAL w, REAL h);
  void DrawEllipse(const Pen* p, REAL x, REAL y, REAL w, REAL h);
  void DrawLine(const Pen* p, REAL x0, REAL y0, REAL x1, REAL y1);
  void FillPath(const SolidBrush* b, const GraphicsPath* p);
  void DrawPath(const Pen* p, const GraphicsPath* path);
  void DrawImage(Bitmap* b, const RectF& to, REAL sx, REAL sy, REAL sw, REAL sh, Unit, const ImageAttributes* = nullptr);
  void DrawImage(Bitmap* b, REAL x, REAL y, REAL w, REAL h);
  void DrawImage(Bitmap* b, long x, long y, int w, int h) { DrawImage(b, static_cast<REAL>(x), static_cast<REAL>(y), static_cast<REAL>(w), static_cast<REAL>(h)); }
  void DrawString(const wchar_t* s, int n, const Font* f, const RectF& r, const StringFormat* fmt, const SolidBrush* b);
  void MeasureString(const wchar_t* s, int n, const Font* f, const RectF& r, const StringFormat* fmt, RectF* out);

 private:
  void Color_(const Color& c);
  void Path_(const GraphicsPath* p);
  _cairo* cr_;
  std::vector<InterpolationMode> saved_;
  InterpolationMode interpolation_ = InterpolationModeBilinear;
};

}  // namespace Gdiplus
