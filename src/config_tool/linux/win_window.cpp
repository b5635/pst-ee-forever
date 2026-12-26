// SPDX-License-Identifier: GPL-2.0-or-later
// include/windows.h: one window on Xlib, its messages, timer, edit fields and message boxes. The window's picture is
// kept here (Wnd::front); without a display it is only that picture, which is all --shot needs.
#include <windows.h>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#undef None
#undef Bool
#undef Status
#include <cairo-xlib.h>
#include <libintl.h>
#include <pango/pangocairo.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <mutex>
#include <utility>
#include <vector>

#include "core/jpeg.h"
#include "win_internal.h"

using pstf::wincompat::Utf8;
using pstf::wincompat::Wide;

extern "C" const unsigned char pstf_icon_begin[], pstf_icon_end[];

struct WndObj {
  WNDPROC proc = nullptr;
  WndObj* parent = nullptr;
  int x = 0, y = 0, w = 1, h = 1;
  std::wstring text;
  cairo_surface_t* front = nullptr;
  RECT dirty{0, 0, 0, 0};
  Window xw = 0;
  DcObj dc;
  // edit field
  bool edit = false, center = false, hidden = false;
  std::wstring cue;
  size_t caret = 0, anchor = 0;  // the selection lies between them
  int px = 14;
  double scroll = 0;
  SUBCLASSPROC sub = nullptr;
};

namespace {
Display* X = nullptr;
bool g_x_tried = false;
Atom a_delete, a_protocols, a_name, a_utf8, a_icon, a_clip, a_paste;
XIC g_ic = nullptr;
WNDCLASSEXW g_class{};
WndObj *g_top = nullptr, *g_focus = nullptr;
std::vector<WndObj*> g_edits;
std::deque<MSG> g_queue;  // the window's thread
std::mutex g_mu;
std::vector<MSG> g_posted;  // any thread
int g_wake[2] = {-1, -1};
bool g_ctrl = false, g_quit = false;
UINT g_timer_ms = 0;
ULONGLONG g_timer_due = 0;
Cursor g_cursors[256] = {};
unsigned g_cursor = 0;

bool Empty(const RECT& r) { return r.right <= r.left || r.bottom <= r.top; }
void Join(RECT* a, const RECT& b) {
  if (Empty(b)) return;
  *a = Empty(*a) ? b : RECT{std::min(a->left, b.left), std::min(a->top, b.top), std::max(a->right, b.right), std::max(a->bottom, b.bottom)};
}
void PostHere(HWND w, UINT m, WPARAM wp = 0, LPARAM lp = 0) { g_queue.push_back({w, m, wp, lp}); }

bool OpenDisplay() {
  if (g_x_tried) return X != nullptr;
  g_x_tried = true;
  X = XOpenDisplay(nullptr);
  if (!X) return false;
  auto atom = [](const char* n) { return XInternAtom(X, n, False); };
  a_delete = atom("WM_DELETE_WINDOW"), a_protocols = atom("WM_PROTOCOLS"), a_name = atom("_NET_WM_NAME"), a_utf8 = atom("UTF8_STRING");
  a_icon = atom("_NET_WM_ICON"), a_clip = atom("CLIPBOARD"), a_paste = atom("PSTF_PASTE");
  return true;
}
void MakeFront(WndObj* w) {
  if (w->front) cairo_surface_destroy(w->front);
  w->front = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w->w, w->h);
}

// ---- edit fields ----
PangoLayout* EditLayout(cairo_t* cr, const WndObj* e, const std::wstring& t) {
  PangoLayout* l = pango_cairo_create_layout(cr);
  PangoFontDescription* d = pango_font_description_from_string("Segoe UI,Selawik,Open Sans,Noto Sans,Ubuntu,Cantarell,DejaVu Sans,sans-serif");
  pango_font_description_set_absolute_size(d, e->px * PANGO_SCALE);
  pango_layout_set_font_description(l, d);
  pango_font_description_free(d);
  const std::string u = Utf8(t.c_str());
  pango_layout_set_text(l, u.data(), static_cast<int>(u.size()));
  return l;
}
double CaretX(PangoLayout* l, const std::wstring& t, size_t at) {
  PangoRectangle r;
  pango_layout_index_to_pos(l, static_cast<int>(Utf8(t.c_str(), static_cast<int>(at)).size()), &r);
  return static_cast<double>(r.x) / PANGO_SCALE;
}
// Where the text starts in the field, so that the caret stays in view.
double TextStart(WndObj* e, PangoLayout* l) {
  int tw = 0;
  pango_layout_get_pixel_size(l, &tw, nullptr);
  if (tw + 2 <= e->w) {
    e->scroll = 0;
    return e->center ? (e->w - tw) / 2.0 : 1;
  }
  const double c = CaretX(l, e->text, e->caret);
  e->scroll = std::clamp(e->scroll, c - (e->w - 3), c);
  return 1 - e->scroll;
}
void PaintEdit(WndObj* e) {
  WndObj* w = e->parent;
  if (!w || !w->front || e->hidden) return;
  DcObj dc;
  SendMessageW(w, WM_CTLCOLOREDIT, reinterpret_cast<WPARAM>(&dc), reinterpret_cast<LPARAM>(e));
  auto set = [](cairo_t* cr, COLORREF c, double a = 1) { cairo_set_source_rgba(cr, (c & 255) / 255.0, (c >> 8 & 255) / 255.0, (c >> 16 & 255) / 255.0, a); };
  cairo_t* cr = cairo_create(w->front);
  cairo_rectangle(cr, e->x, e->y, e->w, e->h);
  cairo_clip(cr);
  set(cr, dc.back);
  cairo_paint(cr);
  const bool cue = e->text.empty() && !e->cue.empty();
  PangoLayout* l = EditLayout(cr, e, cue ? e->cue : e->text);
  int th = 0;
  pango_layout_get_pixel_size(l, nullptr, &th);
  const double x0 = e->x + (cue ? 1 : TextStart(e, l)), y0 = e->y + (e->h - th) / 2.0;
  if (g_focus == e && e->caret != e->anchor) {
    const double a = CaretX(l, e->text, std::min(e->caret, e->anchor)), b = CaretX(l, e->text, std::max(e->caret, e->anchor));
    set(cr, dc.text, 0.3);
    cairo_rectangle(cr, x0 + a, y0, b - a, th);
    cairo_fill(cr);
  }
  set(cr, dc.text, cue ? 0.5 : 1);
  cairo_move_to(cr, x0, y0);
  pango_cairo_show_layout(cr, l);
  if (g_focus == e) {
    set(cr, dc.text);
    cairo_rectangle(cr, std::round(x0 + (cue ? 0 : CaretX(l, e->text, e->caret))), y0, 1, th);
    cairo_fill(cr);
  }
  g_object_unref(l);
  cairo_destroy(cr);
}
size_t EditHit(WndObj* e, int x) {
  cairo_t* cr = cairo_create(e->parent->front);
  PangoLayout* l = EditLayout(cr, e, e->text);
  const double at = x - TextStart(e, l);
  size_t best = 0;
  for (size_t i = 0; i <= e->text.size(); ++i)
    if (std::fabs(CaretX(l, e->text, i) - at) < std::fabs(CaretX(l, e->text, best) - at)) best = i;
  g_object_unref(l);
  cairo_destroy(cr);
  return best;
}

// The window's picture onto the screen, the fields drawn into it first.
void Present(WndObj* w, const RECT& r) {
  if (!w->front || Empty(r)) return;
  for (WndObj* e : g_edits)
    if (e->parent == w && e->x < r.right && e->x + e->w > r.left && e->y < r.bottom && e->y + e->h > r.top) PaintEdit(e);
  if (!w->xw) return;
  XWindowAttributes at;
  if (!XGetWindowAttributes(X, w->xw, &at)) return;
  cairo_surface_t* s = cairo_xlib_surface_create(X, w->xw, at.visual, w->w, w->h);
  cairo_t* cr = cairo_create(s);
  cairo_rectangle(cr, r.left, r.top, r.right - r.left, r.bottom - r.top);
  cairo_clip(cr);
  cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_surface(cr, w->front, 0, 0);
  cairo_paint(cr);
  cairo_destroy(cr);
  cairo_surface_destroy(s);
  XFlush(X);
}
void ShowEdit(WndObj* e) { Present(e->parent, {e->x, e->y, e->x + e->w, e->y + e->h}); }

void Changed(WndObj* e) {
  ShowEdit(e);
  if (e->parent) SendMessageW(e->parent, WM_COMMAND, static_cast<WPARAM>(EN_CHANGE) << 16, reinterpret_cast<LPARAM>(e));
}
void Insert(WndObj* e, const std::wstring& t) {
  const size_t a = std::min(e->caret, e->anchor), b = std::max(e->caret, e->anchor);
  e->text.replace(a, b - a, t);
  e->caret = e->anchor = a + t.size();
  Changed(e);
}
LRESULT EditProc(WndObj* e, UINT m, WPARAM wp, LPARAM lp) {
  const int key = static_cast<int>(wp);
  switch (m) {
    case WM_CHAR:
      if (g_ctrl) {
        if (key == 1) e->anchor = 0, e->caret = e->text.size(), ShowEdit(e);  // Ctrl+A
        if (key == 22 && X && e->parent->xw) XConvertSelection(X, a_clip, a_utf8, a_paste, e->parent->xw, CurrentTime);  // Ctrl+V
        return 0;
      }
      if (key >= 32 && key != 127) Insert(e, std::wstring(1, static_cast<wchar_t>(key)));
      return 0;
    case WM_KEYDOWN:
      if (key == VK_BACK || key == VK_DELETE) {
        if (e->caret == e->anchor) {
          if (key == VK_BACK && e->caret > 0) --e->anchor;
          if (key == VK_DELETE && e->caret < e->text.size()) ++e->anchor;
        }
        if (e->caret != e->anchor) Insert(e, L"");
      } else if (key == VK_LEFT || key == VK_RIGHT || key == VK_HOME || key == VK_END) {
        e->caret = key == VK_HOME ? 0 : key == VK_END ? e->text.size() : key == VK_LEFT ? e->caret - (e->caret > 0) : e->caret + (e->caret < e->text.size());
        e->anchor = e->caret;
        ShowEdit(e);
      }
      return 0;
    case WM_LBUTTONDOWN:
      SetFocus(e);
      e->caret = e->anchor = EditHit(e, static_cast<short>(LOWORD(lp)));
      ShowEdit(e);
      return 0;
    case WM_SETFONT: e->px = reinterpret_cast<GdiObj*>(wp)->px; return 0;
    case EM_SETSEL: e->anchor = static_cast<size_t>(wp), e->caret = lp < 0 ? e->text.size() : std::min(e->text.size(), static_cast<size_t>(lp)); ShowEdit(e); return 0;
    case EM_SETCUEBANNER: e->cue = reinterpret_cast<const wchar_t*>(lp); return 0;
  }
  return 0;
}

// ---- events ----
int VkOf(KeySym k) {
  switch (k) {
    case XK_Return: case XK_KP_Enter: return VK_RETURN;
    case XK_Escape: return VK_ESCAPE;
    case XK_BackSpace: return VK_BACK;
    case XK_Delete: case XK_KP_Delete: return VK_DELETE;
    case XK_Left: case XK_KP_Left: return VK_LEFT;
    case XK_Right: case XK_KP_Right: return VK_RIGHT;
    case XK_Home: case XK_KP_Home: return VK_HOME;
    case XK_End: case XK_KP_End: return VK_END;
    case XK_Prior: case XK_KP_Prior: return VK_PRIOR;
    case XK_Next: case XK_KP_Next: return VK_NEXT;
  }
  if (k >= XK_a && k <= XK_z) return static_cast<int>(k - XK_a) + 'A';
  if (k >= XK_A && k <= XK_Z) return static_cast<int>(k - XK_A) + 'A';
  return 0;
}
std::string KeyText(XKeyEvent* k, KeySym* sym) {
  char buf[128];
  int n;
  if (g_ic) {
    int st = 0;
    n = Xutf8LookupString(g_ic, k, buf, sizeof buf, sym, &st);
    if (st == XBufferOverflow) n = 0;
    if (st == XLookupKeySym) n = 0;
    if (st == XLookupChars) *sym = NoSymbol;
  } else {
    n = XLookupString(k, buf, sizeof buf, sym, nullptr);
  }
  return std::string(buf, static_cast<size_t>(std::max(0, n)));
}
WndObj* EditAt(int x, int y) {
  for (WndObj* e : g_edits)
    if (!e->hidden && x >= e->x && x < e->x + e->w && y >= e->y && y < e->y + e->h) return e;
  return nullptr;
}
void OnEvent(XEvent& ev) {
  WndObj* w = g_top;
  if (!w || ev.xany.window != w->xw) return;
  switch (ev.type) {
    case Expose: {
      const RECT r{ev.xexpose.x, ev.xexpose.y, ev.xexpose.x + ev.xexpose.width, ev.xexpose.y + ev.xexpose.height};
      Present(w, r);
      break;
    }
    case ConfigureNotify:
      if (ev.xconfigure.width == w->w && ev.xconfigure.height == w->h) break;
      w->w = std::max(1, ev.xconfigure.width), w->h = std::max(1, ev.xconfigure.height);
      MakeFront(w);
      InvalidateRect(w, nullptr, FALSE);
      PostHere(w, WM_SIZE, 0, MAKELPARAM(w->w, w->h));
      break;
    case ButtonPress: case ButtonRelease: {
      const bool down = ev.type == ButtonPress;
      const LPARAM at = MAKELPARAM(ev.xbutton.x, ev.xbutton.y);
      if (ev.xbutton.button == Button4 || ev.xbutton.button == Button5) {
        if (down) PostHere(w, WM_MOUSEWHEEL, static_cast<WPARAM>(static_cast<WORD>(ev.xbutton.button == Button4 ? WHEEL_DELTA : -WHEEL_DELTA)) << 16, at);
      } else if (ev.xbutton.button == Button1) {
        WndObj* e = EditAt(ev.xbutton.x, ev.xbutton.y);
        if (e && down) PostHere(e, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(ev.xbutton.x - e->x, ev.xbutton.y - e->y));
        else if (!e || !down) PostHere(w, down ? WM_LBUTTONDOWN : WM_LBUTTONUP, down ? MK_LBUTTON : 0, at);
      }
      break;
    }
    case MotionNotify:
      while (XCheckTypedWindowEvent(X, w->xw, MotionNotify, &ev)) {}  // the newest place only
      PostHere(w, WM_MOUSEMOVE, 0, MAKELPARAM(ev.xmotion.x, ev.xmotion.y));
      if (EditAt(ev.xmotion.x, ev.xmotion.y)) {
        GdiObj text{GdiObj::Cursor, 0, 0, nullptr, nullptr, XC_xterm};
        SetCursor(&text);
      } else {
        PostHere(w, WM_SETCURSOR, 0, HTCLIENT);
      }
      break;
    case LeaveNotify: PostHere(w, WM_MOUSELEAVE); break;
    case FocusIn: PostHere(w, WM_ACTIVATE, 1); break;
    case FocusOut: PostHere(w, WM_ACTIVATE, WA_INACTIVE); break;
    case KeyPress: {
      g_ctrl = (ev.xkey.state & ControlMask) != 0;
      KeySym sym = NoSymbol;
      const std::wstring t = Wide(KeyText(&ev.xkey, &sym));
      WndObj* to = g_focus ? g_focus : w;
      if (const int vk = VkOf(sym)) PostHere(to, WM_KEYDOWN, static_cast<WPARAM>(vk));
      for (const wchar_t c : t) PostHere(to, WM_CHAR, static_cast<WPARAM>(c));
      break;
    }
    case SelectionNotify: {
      Atom type;
      int bits;
      unsigned long n = 0, left = 0;
      unsigned char* data = nullptr;
      if (ev.xselection.property && XGetWindowProperty(X, w->xw, a_paste, 0, 4096, True, a_utf8, &type, &bits, &n, &left, &data) == Success && data) {
        std::wstring t = Wide(std::string(reinterpret_cast<char*>(data), n));
        t.erase(std::remove_if(t.begin(), t.end(), [](wchar_t c) { return c < 32; }), t.end());
        if (g_focus && g_focus->edit) Insert(g_focus, t);
      }
      if (data) XFree(data);
      break;
    }
    case ClientMessage:
      if (static_cast<Atom>(ev.xclient.data.l[0]) == a_delete) PostHere(w, WM_CLOSE);
      break;
  }
}
void Pump() {
  while (X && XPending(X)) {
    XEvent ev;
    XNextEvent(X, &ev);
    if (!XFilterEvent(&ev, 0)) OnEvent(ev);
  }
  std::lock_guard<std::mutex> l(g_mu);
  for (const MSG& m : g_posted) g_queue.push_back(m);
  g_posted.clear();
}
// The next message that is ready: posted and input first, then painting, then the timer, as Windows has it.
bool Next(MSG* m) {
  Pump();
  if (!g_queue.empty()) {
    *m = g_queue.front();
    g_queue.pop_front();
    return true;
  }
  if (g_top && !Empty(g_top->dirty)) return *m = {g_top, WM_PAINT, 0, 0}, true;
  if (g_top && g_timer_ms && GetTickCount64() >= g_timer_due) {
    g_timer_due = GetTickCount64() + g_timer_ms;
    return *m = {g_top, WM_TIMER, 1, 0}, true;
  }
  return false;
}
void Wait(int ms) {
  if (g_timer_ms) {
    const long long until = static_cast<long long>(g_timer_due) - static_cast<long long>(GetTickCount64());
    ms = ms < 0 ? static_cast<int>(std::max(0ll, until)) : std::min(ms, static_cast<int>(std::max(0ll, until)));
  }
  pollfd f[2] = {{g_wake[0], POLLIN, 0}, {X ? ConnectionNumber(X) : -1, POLLIN, 0}};
  if (X) XFlush(X);
  poll(f, 2, ms);
  char drop[64];
  if (f[0].revents & POLLIN) [[maybe_unused]] const ssize_t n = read(g_wake[0], drop, sizeof drop);
}

cairo_surface_t* Icon(int size) {  // the entry of app.ico nearest above `size`: PNG or 32-bit BMP
  const unsigned char* f = pstf_icon_begin;
  auto u16 = [&](size_t at) { return f[at] | f[at + 1] << 8; };
  auto u32 = [&](size_t at) { return static_cast<uint32_t>(u16(at)) | static_cast<uint32_t>(u16(at + 2)) << 16; };
  int best = -1, best_w = 0;
  for (int i = 0; i < u16(4); ++i) {
    const int w = f[6 + i * 16] ? f[6 + i * 16] : 256;
    if (best < 0 || (best_w < size ? w > best_w : w >= size && w < best_w)) best = i, best_w = w;
  }
  if (best < 0) return nullptr;
  const size_t n = u32(6 + static_cast<size_t>(best) * 16 + 8), at = u32(6 + static_cast<size_t>(best) * 16 + 12);
  if (at + n > static_cast<size_t>(pstf_icon_end - f)) return nullptr;
  pstf::Pixels p;
  if (!pstf::DecodePng(f + at, n, &p)) {
    p.w = p.h = best_w;
    p.rgba.resize(static_cast<size_t>(p.w) * p.h * 4);
    if (u16(at + 14) != 32 || n < 40 + p.rgba.size()) return nullptr;
    for (int y = 0; y < p.h; ++y)
      for (int x = 0; x < p.w; ++x) {
        const unsigned char* s = f + at + 40 + (static_cast<size_t>(p.h - 1 - y) * p.w + x) * 4;
        uint8_t* d = &p.rgba[(static_cast<size_t>(y) * p.w + x) * 4];
        d[0] = s[2], d[1] = s[1], d[2] = s[0], d[3] = s[3];
      }
  }
  cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, p.w, p.h);
  uint32_t* to = reinterpret_cast<uint32_t*>(cairo_image_surface_get_data(s));
  for (size_t i = 0; i < static_cast<size_t>(p.w) * p.h; ++i) {
    const uint32_t a = p.rgba[i * 4 + 3];
    to[i] = a << 24 | p.rgba[i * 4] * a / 255 << 16 | p.rgba[i * 4 + 1] * a / 255 << 8 | p.rgba[i * 4 + 2] * a / 255;
  }
  cairo_surface_mark_dirty(s);
  return s;
}
void SetXIcon(Window w) {
  cairo_surface_t* s = Icon(64);
  if (!s) return;
  const int iw = cairo_image_surface_get_width(s), ih = cairo_image_surface_get_height(s);
  const uint32_t* px = reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(s));
  std::vector<unsigned long> d{static_cast<unsigned long>(iw), static_cast<unsigned long>(ih)};
  d.insert(d.end(), px, px + static_cast<size_t>(iw) * ih);
  XChangeProperty(X, w, a_icon, XA_CARDINAL, 32, PropModeReplace, reinterpret_cast<unsigned char*>(d.data()), static_cast<int>(d.size()));
  cairo_surface_destroy(s);
}
void SetXTitle(Window w, const std::wstring& t) {
  const std::string u = Utf8(t.c_str());
  XChangeProperty(X, w, a_name, a_utf8, 8, PropModeReplace, reinterpret_cast<const unsigned char*>(u.data()), static_cast<int>(u.size()));
  Xutf8SetWMProperties(X, w, u.c_str(), u.c_str(), nullptr, 0, nullptr, nullptr, nullptr);
}
Window MakeXWindow(int w, int h) {
  const Window xw = XCreateSimpleWindow(X, DefaultRootWindow(X), 0, 0, static_cast<unsigned>(w), static_cast<unsigned>(h), 0, 0, 0);
  XSetWindowBackgroundPixmap(X, xw, 0);  // no flash of another colour while it is resized
  XSelectInput(X, xw, ExposureMask | StructureNotifyMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | LeaveWindowMask | FocusChangeMask | KeyPressMask);
  XSetWMProtocols(X, xw, &a_delete, 1);
  char name[] = "pst_forever_config";
  XClassHint cls{name, name};
  XSetClassHint(X, xw, &cls);
  SetXIcon(xw);
  return xw;
}
}  // namespace

namespace pstf::wincompat {
cairo_surface_t* SurfaceOf(HDC dc) { return dc->wnd ? dc->wnd->front : dc->bitmap ? dc->bitmap->surface : nullptr; }
}  // namespace pstf::wincompat

// ---- windows ----
WORD RegisterClassExW(const WNDCLASSEXW* c) {
  g_class = *c;
  return 1;
}
HWND CreateWindowExW(DWORD, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, HWND parent, void*, HINSTANCE, void*) {
  auto* o = new WndObj;
  o->parent = parent, o->w = std::max(1, w), o->h = std::max(1, h), o->text = text;
  if (style & WS_CHILD) {
    o->edit = wcscmp(cls, L"EDIT") == 0, o->center = (style & ES_CENTER) != 0;
    o->x = x, o->y = y, o->caret = o->anchor = o->text.size();
    g_edits.push_back(o);
    return o;
  }
  if (g_wake[0] < 0 && pipe2(g_wake, O_CLOEXEC | O_NONBLOCK) != 0) g_wake[0] = -1;
  o->proc = g_class.lpfnWndProc, g_top = o;
  o->dc.wnd = o;
  MakeFront(o);
  if (OpenDisplay()) {
    o->xw = MakeXWindow(o->w, o->h);
    SetXTitle(o->xw, o->text);
    if (XIM im = XOpenIM(X, nullptr, nullptr, nullptr))
      g_ic = XCreateIC(im, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, o->xw, XNFocusWindow, o->xw, nullptr);
  }
  SendMessageW(o, WM_CREATE, 0, 0);
  InvalidateRect(o, nullptr, FALSE);
  return o;
}
BOOL DestroyWindow(HWND w) {
  if (!w) return FALSE;
  if (g_focus == w) g_focus = nullptr;
  g_queue.erase(std::remove_if(g_queue.begin(), g_queue.end(), [w](const MSG& m) { return m.hwnd == w; }), g_queue.end());
  if (w->edit) {
    g_edits.erase(std::remove(g_edits.begin(), g_edits.end(), w), g_edits.end());
    const RECT r{w->x, w->y, w->x + w->w, w->y + w->h};
    InvalidateRect(w->parent, &r, FALSE);
  } else {
    SendMessageW(w, WM_DESTROY, 0, 0);
    if (w->xw) XDestroyWindow(X, w->xw), XFlush(X);
    if (w->front) cairo_surface_destroy(w->front);
    g_top = nullptr, g_timer_ms = 0;
  }
  delete w;
  return TRUE;
}
BOOL ShowWindow(HWND w, int how) {
  if (w->edit) {
    w->hidden = how == SW_HIDE;
    const RECT r{w->x, w->y, w->x + w->w, w->y + w->h};
    return InvalidateRect(w->parent, &r, FALSE);
  }
  if (!w->xw) return FALSE;
  MINMAXINFO mm{};
  SendMessageW(w, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&mm));
  XSizeHints sh{};
  sh.flags = PMinSize;
  sh.min_width = mm.ptMinTrackSize.x, sh.min_height = mm.ptMinTrackSize.y;
  XSetWMNormalHints(X, w->xw, &sh);
  if (how == SW_SHOWMAXIMIZED) {
    Atom st[2] = {XInternAtom(X, "_NET_WM_STATE_MAXIMIZED_VERT", False), XInternAtom(X, "_NET_WM_STATE_MAXIMIZED_HORZ", False)};
    XChangeProperty(X, w->xw, XInternAtom(X, "_NET_WM_STATE", False), XA_ATOM, 32, PropModeReplace, reinterpret_cast<unsigned char*>(st), 2);
  }
  XMapWindow(X, w->xw);
  XFlush(X);
  return TRUE;
}
BOOL UpdateWindow(HWND w) {
  if (!Empty(w->dirty)) SendMessageW(w, WM_PAINT, 0, 0);
  return TRUE;
}
BOOL SetWindowPos(HWND w, HWND, int x, int y, int cx, int cy, UINT) {
  w->x = x, w->y = y, w->w = std::max(1, cx), w->h = std::max(1, cy);
  return InvalidateRect(w->parent, nullptr, FALSE);
}
BOOL SetWindowTextW(HWND w, const wchar_t* text) {
  if (w->text == text) return TRUE;
  w->text = text;
  if (w->edit) w->caret = w->anchor = w->text.size(), Changed(w);
  else if (w->xw) SetXTitle(w->xw, w->text);
  return TRUE;
}
int GetWindowTextW(HWND w, wchar_t* out, int cap) {
  const size_t n = std::min(w->text.size(), static_cast<size_t>(cap - 1));
  std::copy_n(w->text.begin(), n, out);
  out[n] = 0;
  return static_cast<int>(n);
}
BOOL GetClientRect(HWND w, RECT* r) {
  *r = w ? RECT{0, 0, w->w, w->h} : RECT{0, 0, 1, 1};
  return w != nullptr;
}
BOOL GetWindowRect(HWND w, RECT* r) { return GetClientRect(w, r); }  // the frame is the desktop's
HWND GetParent(HWND w) { return w->parent; }
HWND GetFocus() { return g_focus ? g_focus : g_top; }
HWND SetFocus(HWND w) {
  WndObj* was = g_focus;
  g_focus = w && w->edit ? w : nullptr;
  if (was == g_focus) return was;
  if (was) SendMessageW(was, WM_KILLFOCUS, 0, 0);
  if (g_top) InvalidateRect(g_top, nullptr, FALSE);  // the search box's frame shows the focus
  return was;
}
short GetKeyState(int vk) { return static_cast<short>(vk == VK_CONTROL && g_ctrl ? 0x8000 : 0); }
int GetSystemMetrics(int what) { return what == SM_CXSMICON || what == SM_CYSMICON ? 16 : 32; }
UINT_PTR SetTimer(HWND, UINT_PTR id, UINT ms, void*) {
  g_timer_ms = ms, g_timer_due = GetTickCount64() + ms;
  return id;
}
HCURSOR LoadCursorW(HINSTANCE, const wchar_t* id) {
  static GdiObj arrow{GdiObj::Cursor, 0, 0, nullptr, nullptr, XC_left_ptr}, we{GdiObj::Cursor, 0, 0, nullptr, nullptr, XC_sb_h_double_arrow},
      hand{GdiObj::Cursor, 0, 0, nullptr, nullptr, XC_hand2};
  return id == IDC_HAND ? &hand : id == IDC_SIZEWE ? &we : &arrow;
}
HCURSOR SetCursor(HCURSOR c) {
  if (!X || !g_top || !g_top->xw || g_cursor == c->shape) return nullptr;
  g_cursor = c->shape;
  if (!g_cursors[g_cursor]) g_cursors[g_cursor] = XCreateFontCursor(X, g_cursor);
  XDefineCursor(X, g_top->xw, g_cursors[g_cursor]);
  return nullptr;
}
BOOL InvalidateRect(HWND w, const RECT* r, BOOL) {
  if (!w) return FALSE;
  if (w->edit) return ShowEdit(w), TRUE;
  RECT all{0, 0, w->w, w->h}, in = all;
  if (r) IntersectRect(&in, r, &all);
  Join(&w->dirty, in);
  return TRUE;
}
BOOL RedrawWindow(HWND w, const RECT* r, void*, UINT) { return InvalidateRect(w, r, FALSE) && UpdateWindow(w); }
BOOL GetUpdateRect(HWND w, RECT* r, BOOL) {
  if (r) *r = w->dirty;
  return !Empty(w->dirty);
}
BOOL IntersectRect(RECT* out, const RECT* a, const RECT* b) {
  const RECT r{std::max(a->left, b->left), std::max(a->top, b->top), std::min(a->right, b->right), std::min(a->bottom, b->bottom)};
  *out = Empty(r) ? RECT{0, 0, 0, 0} : r;
  return !Empty(r);
}

// ---- messages ----
BOOL SetWindowSubclass(HWND w, SUBCLASSPROC p, UINT_PTR, DWORD_PTR) {
  w->sub = p;
  return TRUE;
}
LRESULT DefSubclassProc(HWND w, UINT m, WPARAM wp, LPARAM lp) { return EditProc(w, m, wp, lp); }
LRESULT DefWindowProcW(HWND, UINT m, WPARAM, LPARAM) {
  if (m == WM_SETCURSOR) SetCursor(LoadCursorW(nullptr, IDC_ARROW));
  return 0;
}
LRESULT SendMessageW(HWND w, UINT m, WPARAM wp, LPARAM lp) {
  if (!w) return 0;
  if (w->edit) return w->sub ? w->sub(w, m, wp, lp, 1, 0) : EditProc(w, m, wp, lp);
  return w->proc(w, m, wp, lp);
}
LRESULT DispatchMessageW(const MSG* m) { return SendMessageW(m->hwnd, m->message, m->wParam, m->lParam); }
BOOL PostMessageW(HWND w, UINT m, WPARAM wp, LPARAM lp) {
  {
    std::lock_guard<std::mutex> l(g_mu);
    g_posted.push_back({w, m, wp, lp});
  }
  const char c = 0;
  return write(g_wake[1], &c, 1) == 1;
}
void PostQuitMessage(int) { g_quit = true; }
BOOL PeekMessageW(MSG* m, HWND, UINT, UINT, UINT) { return Next(m); }
BOOL GetMessageW(MSG* m, HWND, UINT, UINT) {
  if (g_top && !g_top->xw) {
    fputs("pst_forever_config: no display to open a window on\n", stderr);
    return FALSE;
  }
  while (!g_quit) {
    if (Next(m)) return TRUE;
    Wait(-1);
  }
  return FALSE;
}
DWORD MsgWaitForMultipleObjects(DWORD, const HANDLE*, BOOL, DWORD ms, DWORD) {
  Wait(static_cast<int>(ms));
  return 0;
}

int MessageBoxW(HWND, const wchar_t* text, const wchar_t* title, UINT type) {
  if (!OpenDisplay()) {
    fprintf(stderr, "%s\n", Utf8(text).c_str());
    return IDCANCEL;
  }
  struct Btn { int id; std::string label; double x = 0, w = 0; };
  auto word = [](const char* k) {  // in the desktop's language, as GTK has it; "_" marks its shortcut
    std::string s = dgettext("gtk30", k);
    s.erase(std::remove(s.begin(), s.end(), '_'), s.end());
    return s;
  };
  std::vector<Btn> b;
  const UINT kind = type & 0xF;
  if (kind == MB_YESNOCANCEL) b = {{IDYES, word("_Yes")}, {IDNO, word("_No")}, {IDCANCEL, word("_Cancel")}};
  else if (kind == MB_OKCANCEL) b = {{IDOK, word("_OK")}, {IDCANCEL, word("_Cancel")}};
  else b = {{IDOK, word("_OK")}};
  WndObj e;  // its font
  cairo_surface_t* probe = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
  cairo_t* pc = cairo_create(probe);
  PangoLayout* l = EditLayout(pc, &e, text);
  pango_layout_set_width(l, 460 * PANGO_SCALE);
  pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
  int tw = 0, th = 0;
  pango_layout_get_pixel_size(l, &tw, &th);
  const int w = std::max(tw, 320) + 48, h = th + 24 + 24 + 34 + 16;
  double right = w - 16;
  for (size_t i = b.size(); i-- > 0;) {
    PangoLayout* bl = EditLayout(pc, &e, Wide(b[i].label));
    int bw = 0;
    pango_layout_get_pixel_size(bl, &bw, nullptr);
    g_object_unref(bl);
    b[i].w = std::max(84, bw + 28), b[i].x = right - b[i].w;
    right -= b[i].w + 10;
  }
  const Window xw = MakeXWindow(w, h);
  SetXTitle(xw, title);
  XSizeHints sh{};
  sh.flags = PMinSize | PMaxSize;
  sh.min_width = sh.max_width = w, sh.min_height = sh.max_height = h;
  XSetWMNormalHints(X, xw, &sh);
  if (g_top && g_top->xw) XSetTransientForHint(X, xw, g_top->xw);
  XMapRaised(X, xw);
  XWindowAttributes at;
  XGetWindowAttributes(X, xw, &at);
  int answer = 0, hot = 0;
  auto paint = [&] {
    cairo_surface_t* s = cairo_xlib_surface_create(X, xw, at.visual, w, h);
    cairo_t* cr = cairo_create(s);
    cairo_push_group(cr);
    cairo_set_source_rgb(cr, 0.13, 0.145, 0.17);
    cairo_paint(cr);
    cairo_set_source_rgb(cr, 0.93, 0.91, 0.88);
    cairo_move_to(cr, 24, 24);
    pango_cairo_show_layout(cr, l);
    for (size_t i = 0; i < b.size(); ++i) {
      const bool main = static_cast<int>(i) == hot;
      cairo_set_source_rgb(cr, main ? 0.82 : 0.23, main ? 0.64 : 0.25, main ? 0.36 : 0.28);
      cairo_rectangle(cr, b[i].x, h - 50, b[i].w, 34);
      cairo_fill(cr);
      PangoLayout* bl = EditLayout(cr, &e, Wide(b[i].label));
      int bw = 0, bh = 0;
      pango_layout_get_pixel_size(bl, &bw, &bh);
      cairo_set_source_rgb(cr, main ? 0.1 : 0.93, main ? 0.07 : 0.91, main ? 0.02 : 0.88);
      cairo_move_to(cr, b[i].x + (b[i].w - bw) / 2, h - 50 + (34 - bh) / 2.0);
      pango_cairo_show_layout(cr, bl);
      g_object_unref(bl);
    }
    cairo_pop_group_to_source(cr);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(s);
    XFlush(X);
  };
  auto over = [&](int x, int y) {
    for (size_t i = 0; i < b.size(); ++i)
      if (x >= b[i].x && x < b[i].x + b[i].w && y >= h - 50 && y < h - 16) return static_cast<int>(i);
    return -1;
  };
  while (!answer) {
    XEvent ev;
    XNextEvent(X, &ev);
    if (ev.xany.window != xw) {  // the window behind only keeps its picture
      if (ev.type == Expose || ev.type == ConfigureNotify) OnEvent(ev);
      continue;
    }
    if (ev.type == Expose) paint();
    if (ev.type == MotionNotify && over(ev.xmotion.x, ev.xmotion.y) >= 0 && over(ev.xmotion.x, ev.xmotion.y) != hot) hot = over(ev.xmotion.x, ev.xmotion.y), paint();
    if (ev.type == ButtonRelease && ev.xbutton.button == Button1 && over(ev.xbutton.x, ev.xbutton.y) >= 0) answer = b[static_cast<size_t>(over(ev.xbutton.x, ev.xbutton.y))].id;
    if (ev.type == KeyPress) {
      const int vk = VkOf(XLookupKeysym(&ev.xkey, 0));
      if (vk == VK_RETURN) answer = b[static_cast<size_t>(hot)].id;
      if (vk == VK_ESCAPE) answer = b.back().id;
      if (vk == VK_LEFT || vk == VK_RIGHT) hot = std::clamp(hot + (vk == VK_LEFT ? -1 : 1), 0, static_cast<int>(b.size()) - 1), paint();
    }
    if (ev.type == ClientMessage) answer = b.back().id;
  }
  XDestroyWindow(X, xw);
  XFlush(X);
  g_object_unref(l);
  cairo_destroy(pc);
  cairo_surface_destroy(probe);
  return answer;
}
HRESULT DwmSetWindowAttribute(HWND w, DWORD attribute, const void* v, DWORD) {
  if (!w || !w->xw || attribute != 20) return 0;
  const char* dark = *static_cast<const BOOL*>(v) ? "dark" : "light";
  XChangeProperty(X, w->xw, XInternAtom(X, "_GTK_THEME_VARIANT", False), a_utf8, 8, PropModeReplace, reinterpret_cast<const unsigned char*>(dark), static_cast<int>(strlen(dark)));
  return 0;
}

// ---- GDI ----
BOOL SystemParametersInfoW(UINT, UINT, void*, UINT) { return TRUE; }
HFONT CreateFontIndirectW(const LOGFONTW* f) { return new GdiObj{GdiObj::Font, std::abs(f->lfHeight), 0, nullptr, nullptr, 0}; }
HGDIOBJ GetStockObject(int) {
  static GdiObj font{GdiObj::Font, 0, 0, nullptr, nullptr, 0};
  font.px = 13 * GetDeviceCaps(nullptr, LOGPIXELSX) / 96;
  return &font;
}
HBRUSH CreateSolidBrush(COLORREF c) { return new GdiObj{GdiObj::Brush, 0, c, nullptr, nullptr, 0}; }
BOOL DeleteObject(HGDIOBJ o) {
  if (o->surface) cairo_surface_destroy(o->surface);
  delete[] o->dib;
  delete o;
  return TRUE;
}
HANDLE LoadImageW(HINSTANCE, const wchar_t*, UINT, int w, int, UINT) {
  cairo_surface_t* s = Icon(w);
  return s ? new GdiObj{GdiObj::Icon, 0, 0, s, nullptr, 0} : nullptr;
}
HDC GetDC(HWND w) { return w ? &w->dc : nullptr; }
int ReleaseDC(HWND w, HDC) {
  if (w) Present(w, std::exchange(w->dc.drawn, RECT{0, 0, 0, 0}));
  return 1;
}
int GetDeviceCaps(HDC, int) {
  static const int dpi = [] {
    if (const char* s = getenv("PSTF_DPI")) return std::clamp(atoi(s), 72, 480);
    const char* r = OpenDisplay() ? XGetDefault(X, "Xft", "dpi") : nullptr;  // what the desktop sets for its scale
    return r ? std::clamp(static_cast<int>(std::lround(atof(r))), 72, 480) : 96;
  }();
  return dpi;
}
HDC CreateCompatibleDC(HDC) { return new DcObj; }
BOOL DeleteDC(HDC dc) {
  delete dc;
  return TRUE;
}
HBITMAP CreateCompatibleBitmap(HDC, int w, int h) { return new GdiObj{GdiObj::Bitmap, 0, 0, cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h), nullptr, 0}; }
HBITMAP CreateDIBSection(HDC, const BITMAPINFO* bi, UINT, void** bits, HANDLE, DWORD) {
  const int w = bi->bmiHeader.biWidth, h = bi->bmiHeader.biHeight;
  auto* o = new GdiObj{GdiObj::Bitmap, h, 0, nullptr, new uint8_t[static_cast<size_t>(w) * h * 4](), static_cast<unsigned>(w)};
  *bits = o->dib;
  return o;
}
HGDIOBJ SelectObject(HDC dc, HGDIOBJ o) {
  HGDIOBJ was = dc->bitmap;
  dc->bitmap = o;
  return was;
}
BOOL BitBlt(HDC to, int x, int y, int w, int h, HDC from, int sx, int sy, DWORD) {
  cairo_t* cr = cairo_create(pstf::wincompat::SurfaceOf(to));
  cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_surface(cr, pstf::wincompat::SurfaceOf(from), x - sx, y - sy);
  cairo_rectangle(cr, x, y, w, h);
  cairo_fill(cr);
  cairo_destroy(cr);
  if (to->wnd) Join(&to->drawn, {x, y, x + w, y + h});
  return TRUE;
}
BOOL PrintWindow(HWND w, HDC to, UINT) {
  GdiObj* b = to->bitmap;
  for (WndObj* e : g_edits) PaintEdit(e);
  cairo_surface_flush(w->front);
  const uint8_t* s = cairo_image_surface_get_data(w->front);
  const size_t stride = static_cast<size_t>(cairo_image_surface_get_stride(w->front)), row = b->shape * 4u;
  for (int y = 0; y < b->px && y < w->h; ++y) memcpy(b->dib + static_cast<size_t>(b->px - 1 - y) * row, s + static_cast<size_t>(y) * stride, std::min(row, stride));
  return TRUE;
}
COLORREF SetTextColor(HDC dc, COLORREF c) { return std::exchange(dc->text, c); }
COLORREF SetBkColor(HDC dc, COLORREF c) { return std::exchange(dc->back, c); }
HDC BeginPaint(HWND w, PAINTSTRUCT* ps) {
  ps->hdc = &w->dc, ps->rcPaint = w->dirty;
  w->dirty = {0, 0, 0, 0};
  return ps->hdc;
}
BOOL EndPaint(HWND w, const PAINTSTRUCT* ps) {
  w->dc.drawn = {0, 0, 0, 0};
  Present(w, ps->rcPaint);
  return TRUE;
}
