// SPDX-License-Identifier: GPL-2.0-or-later
// include/gdiplus.h on Cairo (shapes, pictures) and Pango (text). GDI+ and Cairo agree on the main things: y goes down,
// angles run clockwise, a picture's first pixel covers 0..1.
#include <gdiplus.h>
#include <pango/pangocairo.h>

#include <algorithm>
#include <cmath>

#include "win_internal.h"

namespace Gdiplus {
namespace {
constexpr double kPi = 3.14159265358979323846;

struct Layout {  // a text set in a font, as wide as the format allows
  PangoLayout* p;
  Layout(cairo_t* cr, const wchar_t* s, int n, const Font* f, REAL width, const StringFormat* fmt) : p(pango_cairo_create_layout(cr)) {
    const std::string t = pstf::wincompat::Utf8(s, n);
    pango_layout_set_text(p, t.data(), static_cast<int>(t.size()));
    pango_layout_set_font_description(p, f->desc);
    const bool wrap = !(fmt->flags & StringFormatFlagsNoWrap);
    if (width < 50000) {
      pango_layout_set_width(p, static_cast<int>(std::ceil(width * PANGO_SCALE)));
      if (wrap) pango_layout_set_wrap(p, PANGO_WRAP_WORD_CHAR);
      else pango_layout_set_ellipsize(p, PANGO_ELLIPSIZE_END);
    }
    if (fmt->align == StringAlignmentCenter) pango_layout_set_alignment(p, PANGO_ALIGN_CENTER);
    if (fmt->align == StringAlignmentFar) pango_layout_set_alignment(p, PANGO_ALIGN_RIGHT);
  }
  ~Layout() { g_object_unref(p); }
  Layout(const Layout&) = delete;
};
}  // namespace

// ---- pictures ----
Bitmap::Bitmap(int w, int h, PixelFormat) : surface(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h)) {}
Bitmap::Bitmap(cairo_surface_t* take) : surface(take) {}
Bitmap::Bitmap(int w, int h, const uint8_t* rgba) : Bitmap(w, h) {
  int stride = 0;
  uint32_t* to = Lock(&stride);
  for (int y = 0; to && y < h; ++y)
    for (int x = 0; x < w; ++x, rgba += 4) {
      const uint32_t a = rgba[3];
      auto mul = [a](uint32_t c) { return (c * a + 127) / 255; };
      to[static_cast<size_t>(y) * stride + x] = a << 24 | mul(rgba[0]) << 16 | mul(rgba[1]) << 8 | mul(rgba[2]);
    }
  Unlock();
}
Bitmap::~Bitmap() { cairo_surface_destroy(surface); }
Bitmap* Bitmap::FromHICON(HICON icon) { return icon && icon->surface ? new Bitmap(cairo_surface_reference(icon->surface)) : nullptr; }
UINT Bitmap::GetWidth() const { return static_cast<UINT>(cairo_image_surface_get_width(surface)); }
UINT Bitmap::GetHeight() const { return static_cast<UINT>(cairo_image_surface_get_height(surface)); }
uint32_t* Bitmap::Lock(int* stride) {
  cairo_surface_flush(surface);
  *stride = cairo_image_surface_get_stride(surface) / 4;
  return reinterpret_cast<uint32_t*>(cairo_image_surface_get_data(surface));
}
void Bitmap::Unlock() { cairo_surface_mark_dirty(surface); }

// ---- fonts ----
FontFamily::FontFamily(const wchar_t* name)
    // Segoe UI is Windows' own. The rest are the interface fonts of the usual desktops; fontconfig fills in single signs.
    : names(pstf::wincompat::Utf8(name) + ",Selawik,Open Sans,Noto Sans,Ubuntu,Cantarell,DejaVu Sans,sans-serif") {}
Font::Font(const FontFamily* fam, REAL px, int style, Unit) : desc(pango_font_description_new()) {
  pango_font_description_set_family(desc, fam->names.c_str());
  pango_font_description_set_absolute_size(desc, px * PANGO_SCALE);
  pango_font_description_set_weight(desc, style & FontStyleBold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
}
Font::~Font() { pango_font_description_free(desc); }
const StringFormat& StringFormat::GenericTypographic() {
  static const StringFormat f;
  return f;
}

// ---- drawing ----
Graphics::Graphics(Bitmap* b) : cr_(cairo_create(b->surface)) {}
Graphics::Graphics(HDC dc) : cr_(cairo_create(pstf::wincompat::SurfaceOf(dc))) {}
Graphics::~Graphics() { cairo_destroy(cr_); }

GraphicsState Graphics::Save() {
  cairo_save(cr_);
  saved_.push_back(interpolation_);
  return static_cast<GraphicsState>(saved_.size());
}
void Graphics::Restore(GraphicsState s) {
  for (; s > 0 && saved_.size() >= s; saved_.pop_back()) {
    cairo_restore(cr_);
    interpolation_ = saved_.back();
  }
}

void Graphics::Color_(const Color& c) { cairo_set_source_rgba(cr_, c.r / 255.0, c.g / 255.0, c.b / 255.0, c.a / 255.0); }
void Graphics::Path_(const GraphicsPath* p) {
  cairo_new_path(cr_);
  for (const GraphicsPath::Arc& a : p->arcs) {
    if (a.w <= 0 || a.h <= 0) {
      cairo_line_to(cr_, a.x, a.y);
      continue;
    }
    cairo_save(cr_);
    cairo_translate(cr_, a.x + a.w / 2, a.y + a.h / 2);
    cairo_scale(cr_, a.w / 2, a.h / 2);
    cairo_arc(cr_, 0, 0, 1, a.start * kPi / 180, (a.start + a.sweep) * kPi / 180);
    cairo_restore(cr_);
  }
  if (p->closed) cairo_close_path(cr_);
}

void Graphics::ResetClip() { cairo_reset_clip(cr_); }
void Graphics::SetClip(const RectF& r, CombineMode m) {
  if (m == CombineModeReplace) cairo_reset_clip(cr_);
  cairo_new_path(cr_);
  cairo_rectangle(cr_, r.X, r.Y, std::max(0.f, r.Width), std::max(0.f, r.Height));
  cairo_clip(cr_);
}
void Graphics::SetClip(const Rect& r, CombineMode m) {
  SetClip(RectF(static_cast<REAL>(r.X), static_cast<REAL>(r.Y), static_cast<REAL>(r.Width), static_cast<REAL>(r.Height)), m);
}
void Graphics::SetClip(const GraphicsPath* p, CombineMode m) {
  if (m == CombineModeReplace) cairo_reset_clip(cr_);
  Path_(p);
  cairo_clip(cr_);
}
void Graphics::GetClipBounds(RectF* r) {
  double x0, y0, x1, y1;
  cairo_clip_extents(cr_, &x0, &y0, &x1, &y1);
  *r = RectF(static_cast<REAL>(x0), static_cast<REAL>(y0), static_cast<REAL>(x1 - x0), static_cast<REAL>(y1 - y0));
}

void Graphics::FillRectangle(const SolidBrush* b, const RectF& r) {
  Color_(b->color);
  cairo_new_path(cr_);
  cairo_rectangle(cr_, r.X, r.Y, r.Width, r.Height);
  cairo_fill(cr_);
}
void Graphics::FillRectangle(const LinearGradientBrush* b, const RectF& r) {
  const RectF& g = b->rect;
  const bool down = b->mode == LinearGradientModeVertical;
  cairo_pattern_t* p = cairo_pattern_create_linear(g.X, g.Y, down ? g.X : g.GetRight(), down ? g.GetBottom() : g.Y);
  for (const auto& [at, c] : {std::pair{0.0, b->from}, std::pair{1.0, b->to}})
    cairo_pattern_add_color_stop_rgba(p, at, c.r / 255.0, c.g / 255.0, c.b / 255.0, c.a / 255.0);
  cairo_set_source(cr_, p);
  cairo_pattern_destroy(p);
  cairo_new_path(cr_);
  cairo_rectangle(cr_, r.X, r.Y, r.Width, r.Height);
  cairo_fill(cr_);
}
void Graphics::FillPath(const SolidBrush* b, const GraphicsPath* p) {
  Path_(p);
  Color_(b->color);
  cairo_fill(cr_);
}
void Graphics::DrawPath(const Pen* p, const GraphicsPath* path) {
  Path_(path);
  Color_(p->color);
  cairo_set_line_width(cr_, p->width);
  cairo_stroke(cr_);
}
void Graphics::FillEllipse(const SolidBrush* b, REAL x, REAL y, REAL w, REAL h) {
  GraphicsPath p;
  p.AddArc(x, y, w, h, 0, 360);
  FillPath(b, &p);
}
void Graphics::DrawEllipse(const Pen* p, REAL x, REAL y, REAL w, REAL h) {
  GraphicsPath e;
  e.AddArc(x, y, w, h, 0, 360);
  e.CloseFigure();
  DrawPath(p, &e);
}
void Graphics::DrawLine(const Pen* p, REAL x0, REAL y0, REAL x1, REAL y1) {
  Color_(p->color);
  cairo_set_line_width(cr_, p->width);
  cairo_new_path(cr_);
  cairo_move_to(cr_, x0, y0);
  cairo_line_to(cr_, x1, y1);
  cairo_stroke(cr_);
}

void Graphics::DrawImage(Bitmap* b, REAL x, REAL y, REAL w, REAL h) {
  DrawImage(b, RectF(x, y, w, h), 0, 0, static_cast<REAL>(b->GetWidth()), static_cast<REAL>(b->GetHeight()), UnitPixel);
}
void Graphics::DrawImage(Bitmap* b, const RectF& to, REAL sx, REAL sy, REAL sw, REAL sh, Unit, const ImageAttributes*) {
  if (to.Width <= 0 || to.Height <= 0 || sw <= 0 || sh <= 0) return;
  cairo_save(cr_);
  cairo_new_path(cr_);
  cairo_rectangle(cr_, to.X, to.Y, to.Width, to.Height);
  cairo_clip(cr_);
  cairo_translate(cr_, to.X, to.Y);
  cairo_scale(cr_, to.Width / sw, to.Height / sh);
  cairo_set_source_surface(cr_, b->surface, -sx, -sy);
  cairo_pattern_set_extend(cairo_get_source(cr_), CAIRO_EXTEND_PAD);
  cairo_pattern_set_filter(cairo_get_source(cr_), interpolation_ == InterpolationModeNearestNeighbor     ? CAIRO_FILTER_NEAREST
                                                  : interpolation_ == InterpolationModeHighQualityBicubic ? CAIRO_FILTER_BEST
                                                                                                          : CAIRO_FILTER_GOOD);
  cairo_paint(cr_);
  cairo_restore(cr_);
}

void Graphics::MeasureString(const wchar_t* s, int n, const Font* f, const RectF& r, const StringFormat* fmt, RectF* out) {
  const Layout l(cr_, s, n, f, r.Width, fmt);
  PangoRectangle box;
  pango_layout_get_extents(l.p, nullptr, &box);
  *out = RectF(r.X, r.Y, static_cast<REAL>(box.width) / PANGO_SCALE, static_cast<REAL>(box.height) / PANGO_SCALE);
}
void Graphics::DrawString(const wchar_t* s, int n, const Font* f, const RectF& r, const StringFormat* fmt, const SolidBrush* b) {
  if (r.Width <= 0) return;
  const Layout l(cr_, s, n, f, r.Width, fmt);
  PangoRectangle box;
  pango_layout_get_extents(l.p, nullptr, &box);
  const double h = static_cast<double>(box.height) / PANGO_SCALE;
  const double y = r.Y + (fmt->valign == StringAlignmentCenter ? (r.Height - h) / 2 : fmt->valign == StringAlignmentFar ? r.Height - h : 0);
  Color_(b->color);
  const bool fits = !(fmt->flags & StringFormatFlagsLineLimit) || h <= r.Height + 2;
  if (!fits && fmt->trimming != StringTrimmingWord) {
    pango_layout_set_height(l.p, static_cast<int>((r.Height + 2) * PANGO_SCALE));
    pango_layout_set_ellipsize(l.p, PANGO_ELLIPSIZE_END);
  }
  if (fits || fmt->trimming != StringTrimmingWord) {
    cairo_move_to(cr_, r.X, y);
    pango_cairo_show_layout(cr_, l.p);
    return;
  }
  PangoLayoutIter* it = pango_layout_get_iter(l.p);  // LineLimit: only the lines that fit whole
  do {
    PangoRectangle line;
    pango_layout_iter_get_line_extents(it, nullptr, &line);
    if (static_cast<double>(line.y + line.height) / PANGO_SCALE > r.Height + 2) break;
    cairo_move_to(cr_, r.X + static_cast<double>(line.x) / PANGO_SCALE, y + static_cast<double>(pango_layout_iter_get_baseline(it)) / PANGO_SCALE);
    pango_cairo_show_layout_line(cr_, pango_layout_iter_get_line_readonly(it));
  } while (pango_layout_iter_next_line(it));
  pango_layout_iter_free(it);
}

}  // namespace Gdiplus
