// SPDX-License-Identifier: GPL-2.0-or-later
// The options window: one custom-painted canvas (GDI+, double buffered). Sidebar of categories, cards with
// a preview (looping mp4, still, or a before/after slider you scrub with the mouse), switches, sliders,
// sub switches, recommended / optional badges and install checks; each page ends with its Advanced rows. Light / dark follows Windows unless the user picks one.
#include "ui.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <unordered_map>

#include "config_model.h"
#include "core/foe_items.h"
#include "core/options_catalog.h"
#include "core/presets.h"
#include "core/start_choice.h"
#include "media.h"
#include "platform/files.h"
#include "updater.h"
#include "core/text_en.h"

using namespace Gdiplus;
using namespace cfg;
using pstf::Badge;
using pstf::Feature;
using pstf::Need;
using pstf::Preview;
using pstf::SubKey;
using pstf::TuneKey;

namespace ui {
int g_size_w = 0, g_size_h = 0;
std::string g_open_feature;
std::wstring g_bench;
int g_bench_ms = 6000;
bool g_open_adv = false;
bool g_start_choice = false;
namespace {

// ---- palette ---------------------------------------------------------------------------------
struct Pal {
  DWORD bg, side, card, border, text, dim, faint, accent, on_accent, good, warn, bad, track, hover, warn_bg, shade;
};
const Pal kDark = {0x16171B, 0x1B1C21, 0x22252B, 0x30343C, 0xECE8E0, 0xA3A6AE, 0x70737C, 0xD2A25C,
                   0x1A1306, 0x63BBA0, 0xE0AE4A, 0xD9715F, 0x3A3E47, 0x2C3038, 0x3A3120, 0x0E0F12};
const Pal kLight = {0xF3F0E8, 0xE9E5DA, 0xFFFFFF, 0xDAD4C5, 0x23211D, 0x66625A, 0x9A958A, 0x94601C,
                    0xFFFFFF, 0x2A7F6A, 0xA66E0C, 0xB0402F, 0xD3CDBE, 0xEFEBE0, 0xFFF1CE, 0xCFC9BA};
const Pal* P = &kDark;

Color C(DWORD rgb, BYTE a = 255) { return Color(a, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255); }

// ---- text --------------------------------------------------------------------------------------
// The player texts in the active language (core/text_en.h), as the window's wide strings.
std::wstring Tw(pstf::T t) { return W(pstf::Tx(t)); }
std::wstring Twf(pstf::T t, const std::vector<std::string>& args) { return W(pstf::Txf(t, args)); }
std::string N(const std::wstring& w) {
  if (w.empty()) return std::string();
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}
using pstf::T;

// ---- state -----------------------------------------------------------------------------------
HWND g_wnd, g_search, g_edit;
int g_dpi = 96;
int S(int v) { return MulDiv(v, g_dpi, 96); }
float Sf(float v) { return v * g_dpi / 96.0f; }

std::string g_theme_pref = "auto";  // auto | light | dark
int g_cat = 0;
float g_scroll = 0, g_target = 0, g_content_h = 0;
std::wstring g_search_text;
std::set<std::string> g_open;                // cards with "Details" open
std::map<std::string, float> g_cmp;          // before/after split per media name (0..1)
std::set<std::string> g_cmp_user;            // the user moved it: stop the auto sweep
std::unordered_map<std::string, int> g_idx;  // row id -> g_rows index
std::vector<int> g_unclaimed;                // g_rows indices of keys no feature claims, in file order
std::map<std::string, std::vector<int>> g_adv;  // page id -> its Advanced rows (g_rows indices, file order)
std::wstring g_status;
bool g_first_run = false;
bool g_gone = false;  // the window was destroyed (a --click on Start the game in a --shot run)
// The start choice (--start-choice): the card picked (0 = Vanilla with enhanced graphics, 1 = Recommended) and the party
// switch, which follows the card until the player touches it.
int g_start_pick = 1;
bool g_start_party = pstf::StartPartyDefault(pstf::StartPick::Recommended), g_start_party_set = false;
HICON g_icon_big = nullptr, g_icon_small = nullptr;
Bitmap* g_logo = nullptr;

struct Fonts {
  std::unique_ptr<FontFamily> fam;
  std::unique_ptr<Font> page, title, body, sm, semi, tiny, glyph;
} F;
std::unique_ptr<Bitmap> g_mbmp;
std::unique_ptr<Graphics> g_mg;  // measuring

enum HitKind {
  H_TOGGLE, H_WASD, H_SLIDER, H_VALUE, H_RESET, H_SAMPLE, H_DETAILS, H_LINK, H_NAV, H_THEME, H_SAVE, H_CLOSE,
  H_PAGE_RESET, H_CMP, H_APPLY_REC, H_SKIP, H_MORE, H_MODAL_CLOSE, H_SWALLOW, H_RECHECK, H_SCROLL, H_ADV,
  H_UPD_CHECK, H_UPD_GO, H_UPD_NOTES, H_UPD_LATER, H_PICK_LUA, H_REC_USE, H_REC_KEEP, H_PRESET,
  H_START_PICK, H_START_PARTY, H_START_GO, H_START_TUNE
};
struct Hit {
  RectF r;
  HitKind k;
  int a = 0;
  std::string s;
  double lo = 0, hi = 1, step = 1;
  bool fixed = false;
  bool enabled = true;
};
std::vector<Hit> g_hits;
bool g_record = true;
int g_hover = -1;
int g_drag = -1;  // hit index being dragged
Hit g_drag_hit;
float g_sb_grab = 0;       // scrollbar drag: where in the thumb the mouse took it
float g_modal_scroll = 0, g_modal_max = 0;

// ---- media cache -----------------------------------------------------------------------------
enum class MKind { None, Video, Image, Compare };
struct Media {
  bool loaded = false;
  MKind kind = MKind::None;
  std::unique_ptr<Bitmap> before, after, still;
  std::unique_ptr<media::Video> video;
  bool video_tried = false;
  std::wstring video_path;
  bool big = false;
  // for repainting the picture alone (PaintVideosNow): where it was drawn, what clipped it, its button's hit
  RectF where, clip;
  std::string fid;
  int btn_hit = -1;
  RECT rect{0, 0, 0, 0};  // last painted (window coords)
  unsigned seen = 0;      // paint counter when last drawn
  int w = 16, h = 9;
};
std::map<std::string, Media> g_media;
struct ScaledStill {
  int w = 0, h = 0;
  std::unique_ptr<Bitmap> bmp;
};
std::map<const Bitmap*, ScaledStill> g_scaled;  // stills scaled to the size they were last drawn at (they live as long as g_media)
unsigned g_paint_no = 0;

bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::wstring MediaPath(const std::string& name, const wchar_t* suffix) {
  return g_game + L"\\" + W(pstf::MediaDir()) + L"\\" + W(name) + suffix;
}

// big = the details view: the full 1280x720 clip. A card plays NAME_card.mp4 (small: a page shows ~10 at once).
Media* MediaFor(const Feature& f, bool big = false) {
  if (f.preview == Preview::None || !*f.media) return nullptr;
  Media& m = g_media[std::string(f.media) + (big ? "#big" : "")];
  m.big = big;
  if (!m.loaded) {
    m.loaded = true;
    const std::string n = f.media;
    if (f.preview == Preview::Compare) {
      m.before = media::LoadStill(MediaPath(n, L"_before.jpg"));
      m.after = media::LoadStill(MediaPath(n, L"_after.jpg"));
      if (m.before && m.after) {
        m.kind = MKind::Compare;
        m.w = static_cast<int>(m.after->GetWidth());
        m.h = static_cast<int>(m.after->GetHeight());
      }
    }
    if (m.kind == MKind::None && f.preview != Preview::Image) {
      std::wstring v = MediaPath(n, (std::wstring(L"_card") + media::kClipExt).c_str());
      if (big || !Exists(v)) v = MediaPath(n, media::kClipExt);
      if (media::VideoAvailable() && Exists(v)) {
        m.kind = MKind::Video;
        m.video_path = v;
      }
    }
    if (m.kind == MKind::None || (m.kind == MKind::Video)) {
      m.still = media::LoadStill(MediaPath(n, L".jpg"));
      if (!m.still) m.still = media::LoadStill(MediaPath(n, L".png"));
      if (m.kind == MKind::None && m.still) m.kind = MKind::Image;
      if (m.still) {
        m.w = static_cast<int>(m.still->GetWidth());
        m.h = static_cast<int>(m.still->GetHeight());
      }
    }
  }
  return m.kind == MKind::None ? nullptr : &m;
}

// ---- helpers ---------------------------------------------------------------------------------
std::unique_ptr<StringFormat> NewFmt(bool wrap, StringAlignment al = StringAlignmentNear,
                                     StringAlignment val = StringAlignmentNear) {
  auto f = std::make_unique<StringFormat>(StringFormat::GenericTypographic());
  f->SetFormatFlags(wrap ? (StringFormatFlagsLineLimit | StringFormatFlagsNoClip)
                         : (StringFormatFlagsNoWrap | StringFormatFlagsNoClip));
  f->SetTrimming(wrap ? StringTrimmingWord : StringTrimmingEllipsisCharacter);
  f->SetAlignment(al);
  f->SetLineAlignment(val);
  return f;
}

float TextH(const std::wstring& t, Font* f, float w) {
  if (t.empty()) return 0;
  RectF bb;
  auto fmt = NewFmt(true);
  g_mg->MeasureString(t.c_str(), -1, f, RectF(0, 0, w, 100000), fmt.get(), &bb);
  return std::ceil(bb.Height);
}
float TextW(const std::wstring& t, Font* f) {
  RectF bb;
  auto fmt = NewFmt(false);
  g_mg->MeasureString(t.c_str(), -1, f, RectF(0, 0, 100000, 1000), fmt.get(), &bb);
  return std::ceil(bb.Width);
}
float LineH(Font* f) { return TextH(L"Ag", f, 1000); }

void Txt(Graphics* g, const std::wstring& t, Font* f, RectF r, DWORD col, bool wrap = true,
         StringAlignment al = StringAlignmentNear, StringAlignment val = StringAlignmentNear, BYTE a = 255) {
  if (!g || t.empty()) return;
  SolidBrush b(C(col, a));
  auto fmt = NewFmt(wrap, al, val);
  g->DrawString(t.c_str(), -1, f, r, fmt.get(), &b);
}

void RRPath(GraphicsPath& p, RectF r, float rad) {
  const float d = rad * 2;
  p.AddArc(r.X, r.Y, d, d, 180, 90);
  p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
  p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
  p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
  p.CloseFigure();
}
void FillRR(Graphics* g, RectF r, float rad, DWORD fill, BYTE a = 255) {
  if (!g) return;
  GraphicsPath p;
  RRPath(p, r, rad);
  SolidBrush b(C(fill, a));
  g->FillPath(&b, &p);
}
void StrokeRR(Graphics* g, RectF r, float rad, DWORD col, float w = 1, BYTE a = 255) {
  if (!g) return;
  GraphicsPath p;
  RRPath(p, r, rad);
  Pen pen(C(col, a), w);
  g->DrawPath(&pen, &p);
}

int AddHit(const Hit& h) {
  if (!g_record) return -1;
  g_hits.push_back(h);
  return static_cast<int>(g_hits.size()) - 1;
}
bool Hovered(int idx) { return idx >= 0 && idx == g_hover; }

void Switch(Graphics* g, RectF r, bool on, bool enabled, bool hover) {
  if (!g) return;
  const BYTE a = enabled ? 255 : 110;
  FillRR(g, r, r.Height / 2, on ? P->good : P->track, a);
  if (hover && enabled) StrokeRR(g, r, r.Height / 2, P->text, 1, 70);
  const float pad = Sf(3), d = r.Height - 2 * pad;
  const float x = on ? r.GetRight() - pad - d : r.X + pad;
  SolidBrush kb(C(on ? 0xFFFFFF : P->dim, a));
  g->FillEllipse(&kb, x, r.Y + pad, d, d);
}

// style: 0 normal, 1 primary, 2 ghost
void Button(Graphics* g, RectF r, const std::wstring& text, int style, bool hover, bool enabled = true) {
  if (!g) return;
  const BYTE a = enabled ? 255 : 100;
  if (style == 1) {
    FillRR(g, r, Sf(7), P->accent, hover ? 235 : a);
    Txt(g, text, F.semi.get(), r, P->on_accent, false, StringAlignmentCenter, StringAlignmentCenter, a);
  } else {
    FillRR(g, r, Sf(7), hover && enabled ? P->hover : (style == 2 ? P->bg : P->card), style == 2 ? 0 : 255);
    if (style == 2 && hover) FillRR(g, r, Sf(7), P->hover);
    StrokeRR(g, r, Sf(7), P->border, 1, a);
    Txt(g, text, F.semi.get(), r, P->text, false, StringAlignmentCenter, StringAlignmentCenter, a);
  }
}

float Pill(Graphics* g, float x, float y, const std::wstring& t, DWORD col, bool filled = true) {
  const float w = TextW(t, F.tiny.get()) + Sf(18), h = Sf(20);
  if (g) {
    if (filled) FillRR(g, RectF(x, y, w, h), h / 2, col, 38);
    StrokeRR(g, RectF(x, y, w, h), h / 2, col, 1, filled ? 110 : 150);
    Txt(g, t, F.tiny.get(), RectF(x, y, w, h), col, false, StringAlignmentCenter, StringAlignmentCenter);
  }
  return w;
}

// ---- needs -----------------------------------------------------------------------------------
const char* kUrlHd = "https://www.nexusmods.com/planescapetormentenhancededition/mods/27?tab=files";
const char* kUrlVoice = "https://www.moddb.com/mods/planescape-torment-ee-ai-voiceovers/downloads/pst-revoiced-ee";

bool NeedMet(Need n) {
  switch (n) {
    case Need::Voice: return g_inst.voice_files > 0;
    case Need::HdAreas: return g_inst.hd_areas > 0;
    case Need::HdSprites: return g_inst.hd_sprites > 0;
    case Need::HdEffects: return g_inst.hd_effects > 0;
    case Need::HdAnims: return g_inst.hd_anims > 0;
    case Need::HdPortraits: return g_inst.hd_portraits > 0;
    case Need::LightingData: return g_inst.baked > 0;
    default: return true;
  }
}
std::wstring NeedText(Need n) {
  switch (n) {
    case Need::Voice: return Tw(T::win_need_voice);
    case Need::LightingData: return Tw(T::win_need_lighting);
    case Need::None: return L"";
    default: return Tw(T::win_need_hd);
  }
}
const char* NeedUrl(Need n) { return n == Need::Voice ? kUrlVoice : kUrlHd; }
std::wstring NeedLink(Need n) { return n == Need::Voice ? Tw(T::win_get_voice) : Tw(T::win_get_download); }

// ---- items on a page -------------------------------------------------------------------------
enum class IT { Update, Rec, Warn, Title, Feature, Presets, Setup, Install, Section, Row, Banner, AdvHead };
struct Item {
  IT t;
  const Feature* f = nullptr;
  int row = -1;
  std::wstring text, text2;
  std::string url;
  float h = 0, x = 0, y = 0, w = 0;  // geometry inside the content column, set by DoLayout
};
std::vector<Item> g_items;
bool g_layout_dirty = true;

float Content_W() {
  RECT rc;
  GetClientRect(g_wnd, &rc);
  const float avail = static_cast<float>(rc.right) - Sf(236) - Sf(56);
  return std::min(avail, Sf(1760));
}

int RowOf(const std::string& id) {
  auto it = g_idx.find(id);
  return it == g_idx.end() ? -1 : it->second;
}

std::vector<pstf::IniEntry> g_entries;  // the shipped ini (schema): what the presets set
// A row's value as the window has it now (changed or not), "" for an id it has no row for.
std::string RowValue(const std::string& id) {
  const int ri = RowOf(id);
  return ri >= 0 ? g_rows[ri].value : std::string();
}

bool RowDirty(int ri) { return ri >= 0 && g_rows[ri].value != g_rows[ri].saved; }
bool FeatureDirty(const Feature& f) {
  if (std::string(f.id) == "action:wasd") return g_lua_found && g_wasd_want != WasdApplied();
  if (RowDirty(RowOf(f.id))) return true;
  for (const TuneKey& t : f.tune)
    if (RowDirty(RowOf(t.id))) return true;
  for (const SubKey& sk : f.subs)
    if (RowDirty(RowOf(sk.id))) return true;
  return false;
}
const std::vector<int>& AdvRows(const std::string& cat) {
  static const std::vector<int> none;
  auto it = g_adv.find(cat);
  return it == g_adv.end() ? none : it->second;
}
bool CategoryDirty(const std::string& cat) {
  for (int ri : AdvRows(cat))
    if (RowDirty(ri)) return true;
  for (const Feature* f : pstf::FeaturesOf(cat))
    if (FeatureDirty(*f)) return true;
  return false;
}

bool Matches(const std::wstring& hay, const std::wstring& needle) {
  auto low = [](std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
  };
  return low(hay).find(low(needle)) != std::wstring::npos;
}

bool UpdateBandShown();

void BuildItems() {
  g_items.clear();
  const auto& cats = pstf::Categories();
  const std::string cat = cats[g_cat].id;
  const bool searching = !g_search_text.empty();
  auto add = [&](Item it) { g_items.push_back(std::move(it)); };

  if (UpdateBandShown()) add({IT::Update});
  for (const pstf::RecOffer& o : CurrentOffers()) {
    Item it{IT::Rec, nullptr, RowOf(o.id), W(o.head), W(o.why), o.mark};
    add(it);
  }
  if (!CurrentWarnings().empty()) add({IT::Warn});
  Item title{IT::Title};
  if (searching) {
    title.text = Tw(T::win_search);
    title.text2 = Twf(T::win_results_for, {N(g_search_text)});
  } else {
    title.text = W(cats[g_cat].title);
    title.text2 = W(cats[g_cat].blurb);
  }
  add(title);

  if (searching) {
    int n = 0;
    for (const Feature& f : pstf::Features()) {
      std::wstring hay = W(f.title) + L" " + W(f.blurb) + L" " + W(f.id) + L" " + W(f.details);
      for (const SubKey& sk : f.subs) hay += L" " + W(sk.label);
      if (!Matches(hay, g_search_text) || RowOf(f.id) < 0) {
        if (std::string(f.id) != "action:wasd" || !Matches(hay, g_search_text)) continue;
      }
      Item it{IT::Feature};
      it.f = &f;
      add(it);
      ++n;
    }
    for (int ri : g_unclaimed) {
      const Row& r = g_rows[ri];
      const pstf::RowInfo* inf = pstf::FindRowInfo(r.Id());
      std::wstring hay = W(r.key) + L" " + W(r.help) + L" " + W(r.section);
      if (inf) hay += L" " + W(inf->label) + L" " + W(inf->simple);
      if (!Matches(hay, g_search_text)) continue;
      Item it{IT::Row};
      it.row = ri;
      add(it);
      ++n;
    }
    if (!n) add({IT::Banner, nullptr, -1, Tw(T::win_no_match), L"", ""});
    return;
  }

  if (cat == "start") {
    add({IT::Presets});
    add({IT::Setup});
    add({IT::Install});
    return;
  }
  if (cat == "advanced") {
    std::string last;
    for (int ri : AdvRows(cat)) {
      const Row& r = g_rows[ri];
      if (r.section != last) {
        last = r.section;
        Item s{IT::Section};
        s.text = W(pstf::Tr("section." + r.section, pstf::SectionTitle(r.section).c_str()));
        add(s);
      }
      Item it{IT::Row};
      it.row = ri;
      add(it);
    }
    return;
  }
  if (cat == "audio" && g_inst.voice_files == 0) {
    Item b{IT::Banner};
    b.text = Tw(T::win_no_voice);
    b.text2 = Tw(T::win_no_voice_text);
    b.url = kUrlVoice;
    add(b);
  }
  for (const Feature* f : pstf::FeaturesOf(cat)) {
    Item it{IT::Feature};
    it.f = f;
    add(it);
  }
  // the page's fine tuning: one header that opens and closes, then its rows
  const std::vector<int>& adv = AdvRows(cat);
  if (!adv.empty()) {
    Item s{IT::AdvHead};
    s.text = Tw(T::win_advanced);
    s.text2 = Twf(adv.size() == 1 ? T::win_more_setting : T::win_more_settings, {std::to_string(adv.size())});
    s.url = "adv:" + cat;
    add(s);
    if (g_open.count(s.url))
      for (int ri : adv) {
        Item it{IT::Row};
        it.row = ri;
        add(it);
      }
  }
}

// ---- drawing the items -----------------------------------------------------------------------
std::wstring SampleLabel(const std::string& file) {
  if (file.find("success") != std::string::npos) return L"▶  " + Tw(T::win_sample_success);
  if (file.find("fail") != std::string::npos) return L"▶  " + Tw(T::win_sample_failure);
  return L"▶  " + Tw(T::win_sample_play);
}

std::vector<std::string> SplitSamples(const char* s) {
  std::vector<std::string> out;
  std::string cur;
  for (const char* p = s;; ++p) {
    if (*p == '|' || !*p) {
      if (!cur.empty()) out.push_back(cur);
      cur.clear();
      if (!*p) break;
    } else {
      cur += *p;
    }
  }
  return out;
}

std::wstring Num(const std::string& v) { return W(v); }

const Feature* g_modal = nullptr;  // the feature whose details are open full size
bool g_notes_open = false;         // the update's "What's new" is open full size (never both)
bool ModalOpen() { return g_modal || g_notes_open; }
void SetModal(const Feature* f, bool notes = false) {
  g_modal = f;
  g_notes_open = notes && !f;
  g_modal_scroll = 0;
  g_hover = -1;
  if (g_search) ShowWindow(g_search, ModalOpen() ? SW_HIDE : SW_SHOW);  // a child window would stay above the dimmed backdrop
}

// fid != "": a small "enlarge" button in the corner opens the details of that feature.
void PaintMedia(Graphics* g, Media& m, const std::string& key, RectF r, const std::string& fid = "") {
  if (!g) return;
  m.seen = g_paint_no;
  m.where = r;
  m.fid = fid;
  if (g_record) g->GetClipBounds(&m.clip);  // a whole-window paint: the clip is the page's (or details view's) own
  m.rect = {static_cast<LONG>(r.X), static_cast<LONG>(r.Y), static_cast<LONG>(r.GetRight() + 1),
            static_cast<LONG>(r.GetBottom() + 1)};
  GraphicsPath path;
  RRPath(path, r, Sf(9));
  GraphicsState st = g->Save();
  g->SetClip(&path, CombineModeIntersect);
  SolidBrush back(C(P->shade));
  g->FillRectangle(&back, r);
  // still = true: scaled once with bicubic and kept (the before/after sweep repaints it every frame); a video frame
  // changes every time, so it is scaled as drawn, bilinear (the card clip is about the card's size).
  auto cover = [&](Bitmap* bmp, RectF dest, bool still = true) {
    if (!bmp) return;
    const float bw = static_cast<float>(bmp->GetWidth()), bh = static_cast<float>(bmp->GetHeight());
    const float ra = dest.Width / dest.Height, rb = bw / bh;
    float sw = bw, sh = bh, sx = 0, sy = 0;
    if (rb > ra) { sw = bh * ra; sx = (bw - sw) / 2; } else { sh = bw / ra; sy = (bh - sh) / 2; }
    if (!still) {
      g->SetInterpolationMode(InterpolationModeBilinear);  // only until the clip has been resampled to this size
      g->DrawImage(bmp, dest, sx, sy, sw, sh, UnitPixel);
      return;
    }
    const int dw = std::max(1, static_cast<int>(dest.Width + 0.5f)), dh = std::max(1, static_cast<int>(dest.Height + 0.5f));
    ScaledStill& c = g_scaled[bmp];
    if (!c.bmp || c.w != dw || c.h != dh) {
      c.bmp = std::make_unique<Bitmap>(dw, dh, PixelFormat32bppPARGB);
      c.w = dw;
      c.h = dh;
      Graphics sg(c.bmp.get());
      sg.SetInterpolationMode(InterpolationModeHighQualityBicubic);
      sg.SetPixelOffsetMode(PixelOffsetModeHalf);
      ImageAttributes ia;
      ia.SetWrapMode(WrapModeTileFlipXY);  // no dark seam at the edges
      sg.DrawImage(bmp, RectF(0, 0, static_cast<REAL>(dw), static_cast<REAL>(dh)), sx, sy, sw, sh, UnitPixel, &ia);
    }
    g->SetInterpolationMode(InterpolationModeNearestNeighbor);
    g->DrawImage(c.bmp.get(), std::lround(dest.X), std::lround(dest.Y), dw, dh);
  };
  if (m.kind == MKind::Video) {
    const int dw = std::max(1, static_cast<int>(r.Width + 0.5f)), dh = std::max(1, static_cast<int>(r.Height + 0.5f));
    if (m.video) m.video->Fit(dw, dh);  // the clips are 16:9 like the frame: no crop needed at that size
    Bitmap* fr = m.video ? m.video->Frame() : nullptr;
    if (fr && static_cast<int>(fr->GetWidth()) == dw && static_cast<int>(fr->GetHeight()) == dh) {
      g->SetInterpolationMode(InterpolationModeNearestNeighbor);
      g->DrawImage(fr, std::lround(r.X), std::lround(r.Y), dw, dh);  // whole pixels: a plain copy
    } else if (fr) cover(fr, r, false);
    else if (m.still) cover(m.still.get(), r);
  } else if (m.kind == MKind::Image) {
    cover(m.still.get(), r);
  } else if (m.kind == MKind::Compare) {
    float t = g_cmp.count(key) ? g_cmp[key] : 0.5f;
    cover(m.after.get(), r);
    const float sx = r.X + r.Width * t;
    g->SetClip(RectF(r.X, r.Y, sx - r.X, r.Height), CombineModeIntersect);
    cover(m.before.get(), r);
    g->Restore(st);
    st = g->Save();
    g->SetClip(&path, CombineModeIntersect);
    Pen line(C(0xFFFFFF, 235), Sf(2));
    g->DrawLine(&line, sx, r.Y, sx, r.GetBottom());
    const float hd = Sf(26);
    SolidBrush hb(C(0xFFFFFF, 245));
    g->FillEllipse(&hb, sx - hd / 2, r.Y + r.Height / 2 - hd / 2, hd, hd);
    Txt(g, L"‹›", F.semi.get(), RectF(sx - hd / 2, r.Y + r.Height / 2 - hd / 2, hd, hd), 0x20201E, false,
        StringAlignmentCenter, StringAlignmentCenter);
    // Not the original game on the left: the mod's own flat fog, and the lit picture without the particles.
    const bool fog = key == "volumetric_fog", dust = key == "particles";
    const std::wstring lb = Tw(fog ? T::win_flat_fog : dust ? T::change_off : T::win_vanilla);
    const std::wstring la = Tw(fog ? T::win_volumetric_fog : dust ? T::change_on : T::win_with_mod);
    const float pad = Sf(8), lh = Sf(20);
    const float lw = TextW(lb, F.tiny.get()) + Sf(16), aw = TextW(la, F.tiny.get()) + Sf(16);
    if (sx - r.X > lw + pad * 2) {
      FillRR(g, RectF(r.X + pad, r.Y + pad, lw, lh), lh / 2, 0x000000, 150);
      Txt(g, lb, F.tiny.get(), RectF(r.X + pad, r.Y + pad, lw, lh), 0xFFFFFF, false, StringAlignmentCenter, StringAlignmentCenter);
    }
    if (r.GetRight() - sx > aw + pad * 2) {
      FillRR(g, RectF(r.GetRight() - pad - aw, r.Y + pad, aw, lh), lh / 2, 0x000000, 150);
      Txt(g, la, F.tiny.get(), RectF(r.GetRight() - pad - aw, r.Y + pad, aw, lh), 0xFFFFFF, false, StringAlignmentCenter,
          StringAlignmentCenter);
    }
    Hit h;
    h.r = r;
    h.k = H_CMP;
    h.s = key;
    AddHit(h);
  }
  g->Restore(st);
  StrokeRR(g, r, Sf(9), P->border, 1);
  if (!fid.empty()) {
    const float d = Sf(28);
    RectF b(r.GetRight() - d - Sf(8), r.GetBottom() - d - Sf(8), d, d);
    Hit h;
    h.r = b;
    h.k = H_DETAILS;
    h.s = fid;
    int hi = AddHit(h);
    if (g_record) m.btn_hit = hi;
    else hi = m.btn_hit;  // a partial paint records no hits: keep the hover look of the last full one
    FillRR(g, b, Sf(7), 0x000000, Hovered(hi) ? 215 : 150);
    Pen pen(C(0xFFFFFF, 235), Sf(1.8f));
    const float q = Sf(5), l = Sf(5);  // four corner brackets: "make it bigger"
    const float x0 = b.X + q + 1, y0 = b.Y + q + 1, x1 = b.GetRight() - q - 1, y1 = b.GetBottom() - q - 1;
    g->DrawLine(&pen, x0, y0 + l, x0, y0); g->DrawLine(&pen, x0, y0, x0 + l, y0);
    g->DrawLine(&pen, x1 - l, y0, x1, y0); g->DrawLine(&pen, x1, y0, x1, y0 + l);
    g->DrawLine(&pen, x0, y1 - l, x0, y1); g->DrawLine(&pen, x0, y1, x0 + l, y1);
    g->DrawLine(&pen, x1 - l, y1, x1, y1); g->DrawLine(&pen, x1, y1, x1, y1 - l);
  }
}

// The feature's badge: what we suggest, whatever the switch says now.
float FeatureBadge(Graphics* g, const Feature& f, const Row* row, float x, float y) {
  const Badge b = pstf::BadgeFor(f.rec, row ? std::string_view(row->def) : std::string_view());
  const DWORD col = b == Badge::Recommended ? P->good : b == Badge::NotRecommended ? P->warn : P->dim;
  return Pill(g, x, y, W(pstf::BadgeText(b)), col, b != Badge::Optional);
}

// What another switch being off takes away from this key (staged values, saved or not).
pstf::Blocker BlockedRow(const std::string& id) {
  return pstf::BlockedBy(id, [](const std::string& k) {
    const int i = RowOf(k);
    return i < 0 ? 1 : static_cast<int>(strtol(g_rows[i].value.c_str(), nullptr, 0));
  });
}

// A small switch with its label (a feature's sub switches). Returns the height used.
float SubSwitch(Graphics* g, const SubKey& sk, float x, float y, float w, bool fixed = false) {
  const int ri = RowOf(sk.id);
  if (ri < 0) return 0;
  const Row& r = g_rows[ri];
  const float rh = Sf(28), sw = Sf(36), sh = Sf(20);
  if (g) {
    const pstf::Blocker block = BlockedRow(sk.id);
    const bool can = r.available && block.id.empty();
    RectF sr(x, y + (rh - sh) / 2, sw, sh);
    Hit h;
    h.r = RectF(x, y, w, rh);  // the label toggles too
    h.k = H_TOGGLE;
    h.a = ri;
    h.enabled = can;
    h.fixed = fixed;
    const int hi = AddHit(h);
    Switch(g, sr, r.value == "1", can, Hovered(hi));
    const std::wstring label = W(sk.label) + (block.id.empty() ? L"" : L"  (" + W(block.text) + L")");
    Txt(g, label, F.sm.get(), RectF(x + sw + Sf(10), y, w - sw - Sf(10), rh),
        !can ? P->faint : (RowDirty(ri) ? P->accent : P->text), false,
        StringAlignmentNear, StringAlignmentCenter);
  }
  return rh;
}

// The items enemies carry and how likely each is (core/foe_items.h), as the slider above stands. Returns the height used.
float FoeTable(Graphics* g, float x, float y, float w, bool on) {
  const float lh = Sf(24), cw = std::clamp(w * 0.12f, Sf(44), Sf(90)), pad = Sf(12);
  const float h = lh * (pstf::foe::kTableRows + 1) + Sf(12);
  if (!g) return h;
  const int row = RowOf(pstf::foe::kKeyChance);
  const int scale = row < 0 ? 100 : atoi(g_rows[row].value.c_str());
  FillRR(g, RectF(x, y, w, h), Sf(8), P->bg);
  StrokeRR(g, RectF(x, y, w, h), Sf(8), P->border);
  const float x0 = x + w - pad - pstf::foe::kBands * cw;
  float ty = y + Sf(6);
  Txt(g, Tw(T::foe_table_head), F.sm.get(), RectF(x + pad, ty, x0 - x - pad, lh), P->dim, false, StringAlignmentNear, StringAlignmentCenter);
  for (int b = 0; b < pstf::foe::kBands; ++b)
    Txt(g, W(pstf::foe::BandText(b)), F.semi.get(), RectF(x0 + b * cw, ty, cw, lh), on ? P->text : P->faint, false, StringAlignmentCenter,
        StringAlignmentCenter);
  for (int i = 0; i < pstf::foe::kTableRows; ++i) {
    ty += lh;
    const pstf::foe::TableRow r = pstf::foe::TableRowAt(i, scale);
    if (r.head) {
      Pen line(C(P->border), 1);
      g->DrawLine(&line, x + pad, ty, x + w - pad, ty);
      Txt(g, W(r.text), F.semi.get(), RectF(x + pad, ty, w - 2 * pad, lh), on ? P->accent : P->faint, false, StringAlignmentNear,
          StringAlignmentCenter);
      continue;
    }
    Txt(g, W(r.text), F.sm.get(), RectF(x + pad + Sf(12), ty, x0 - x - pad - Sf(14), lh), on ? P->text : P->faint, false, StringAlignmentNear,
        StringAlignmentCenter);
    for (int b = 0; b < pstf::foe::kBands; ++b)
      Txt(g, W(r.cell[b]), F.sm.get(), RectF(x0 + b * cw, ty, cw, lh), on && r.cell[b] != "-" ? P->text : P->faint, false,
          StringAlignmentCenter, StringAlignmentCenter);
  }
  return h;
}

// A feature card. g == nullptr measures. Returns its height.
float RunFeature(Graphics* g, const Feature& f, float x, float y, float w) {
  const std::string id = f.id;
  const bool is_wasd = id == "action:wasd";
  const int ri = RowOf(id);
  Row* row = ri >= 0 ? &g_rows[ri] : nullptr;
  const bool is_switch = is_wasd || (row && row->kind == pstf::IniKind::Bool);
  const pstf::Blocker block = BlockedRow(id);
  const bool enabled = (is_wasd ? g_lua_found : (row ? row->available : true)) && block.id.empty();
  const float pad = Sf(18), gap = Sf(18);
  Media* m = MediaFor(f);
  const float mw = m ? Sf(300) : 0, mh = mw * 9 / 16;
  const float tx = x + pad + (m ? mw + gap : 0), tw = x + w - pad - tx;
  float ty = y + pad;
  const bool on = is_wasd ? g_wasd_want : (row && row->value == "1");

  // title + switch
  const float sw_w = Sf(46), sw_h = Sf(26);
  const float title_w = tw - (is_switch ? sw_w + Sf(12) : 0);
  const std::wstring title = W(f.title);
  const float th = TextH(title, F.title.get(), title_w);
  if (g) {
    Txt(g, title, F.title.get(), RectF(tx, ty, title_w, th), P->text);
    if (is_switch) {
      RectF sr(x + w - pad - sw_w, ty - Sf(1), sw_w, sw_h);
      Hit h;
      h.r = sr;
      h.k = is_wasd ? H_WASD : H_TOGGLE;
      h.a = ri;
      h.enabled = enabled;
      const int hi = AddHit(h);
      Switch(g, sr, on, enabled, Hovered(hi));
    }
  }
  ty += std::max(th, is_switch ? sw_h : 0.f) + Sf(6);

  // badge
  if (is_wasd || row) {
    FeatureBadge(g, f, row, tx, ty);
    ty += Sf(26);
  }
  // blurb
  const std::wstring blurb = W(f.blurb);
  const float bh = TextH(blurb, F.body.get(), tw);
  Txt(g, blurb, F.body.get(), RectF(tx, ty, tw, bh), P->dim);
  ty += bh + Sf(12);
  if (!block.id.empty()) {
    const std::wstring note = W(block.text) + L".";
    const float nh = TextH(note, F.semi.get(), tw);
    if (g) Txt(g, note, F.semi.get(), RectF(tx, ty, tw, nh), P->warn);
    ty += nh + Sf(8);
  }

  // missing files
  if (f.need != Need::None && !NeedMet(f.need)) {
    const std::wstring note = NeedText(f.need);
    const float nw = tw - Sf(24);
    const float nh = TextH(note, F.sm.get(), nw);
    const float bth = Sf(28);
    const float box_h = nh + Sf(14) + bth + Sf(6);
    if (g) {
      FillRR(g, RectF(tx, ty, tw, box_h), Sf(8), P->warn_bg);
      StrokeRR(g, RectF(tx, ty, tw, box_h), Sf(8), P->warn, 1, 120);
      Txt(g, note, F.sm.get(), RectF(tx + Sf(12), ty + Sf(8), nw, nh), P->warn);
      const std::wstring lk = NeedLink(f.need);
      const float lw = TextW(lk, F.semi.get()) + Sf(26);
      RectF br(tx + Sf(12), ty + Sf(8) + nh + Sf(6), lw, bth - Sf(4));
      Hit h;
      h.r = br;
      h.k = H_LINK;
      h.s = NeedUrl(f.need);
      const int hi = AddHit(h);
      Button(g, br, lk, 0, Hovered(hi));
    }
    ty += box_h + Sf(12);
  }

  // fine tuning
  for (const TuneKey& t : f.tune) {
    const int tr = RowOf(t.id);
    if (tr < 0) continue;
    Row& r = g_rows[tr];
    const float rh = Sf(32);
    const float lab_w = std::min(Sf(210), tw * 0.42f);
    const float val_w = Sf(96);
    if (g) {
      const bool off = !BlockedRow(t.id).id.empty();
      Txt(g, W(t.label), F.sm.get(), RectF(tx, ty, lab_w, rh), off ? P->faint : P->dim, false, StringAlignmentNear, StringAlignmentCenter);
      const float sx0 = tx + lab_w + Sf(8), sx1 = tx + tw - val_w - Sf(30);
      const float cy = ty + rh / 2;
      const float v = static_cast<float>(atoi(r.value.c_str()));
      const float frac = std::clamp((v - t.lo) / static_cast<float>(t.hi - t.lo), 0.f, 1.f);
      if (sx1 > sx0 + Sf(40)) {
        FillRR(g, RectF(sx0, cy - Sf(2.5f), sx1 - sx0, Sf(5)), Sf(2.5f), P->track);
        FillRR(g, RectF(sx0, cy - Sf(2.5f), (sx1 - sx0) * frac, Sf(5)), Sf(2.5f), off ? P->faint : P->accent);
        Hit h;
        h.r = RectF(sx0 - Sf(8), ty, sx1 - sx0 + Sf(16), rh);
        h.k = H_SLIDER;
        h.a = tr;
        h.lo = t.lo;
        h.hi = t.hi;
        h.step = t.step;
        h.s = std::to_string(static_cast<int>(sx0)) + "," + std::to_string(static_cast<int>(sx1));
        h.lo = t.lo;
        const int hi = off ? -2 : AddHit(h);
        const float kx = sx0 + (sx1 - sx0) * frac, kd = Sf(16);
        SolidBrush kb(C(0xFFFFFF));
        Pen kp(C(P->accent), Sf(2));
        g->FillEllipse(&kb, kx - kd / 2, cy - kd / 2, kd, kd);
        g->DrawEllipse(&kp, kx - kd / 2, cy - kd / 2, kd, kd);
        if (Hovered(hi) || g_drag == hi) {
          Pen hp(C(P->accent, 90), Sf(5));
          g->DrawEllipse(&hp, kx - kd / 2 - 2, cy - kd / 2 - 2, kd + 4, kd + 4);
        }
      }
      const std::string word = pstf::OptionValueName(t.id, atoi(r.value.c_str()));
      const std::wstring vt = !word.empty() ? W(word) : Num(r.value) + (*t.unit ? L" " + W(t.unit) : L"");
      RectF vr(tx + tw - val_w - Sf(24), ty + Sf(3), val_w, rh - Sf(6));
      Hit h;
      h.r = vr;
      h.k = H_VALUE;
      h.a = tr;
      h.lo = t.lo;
      h.hi = t.hi;
      h.step = t.step;
      const int hi = off ? -2 : AddHit(h);
      FillRR(g, vr, Sf(6), Hovered(hi) ? P->hover : P->bg);
      StrokeRR(g, vr, Sf(6), P->border);
      Txt(g, vt, F.sm.get(), vr, off ? P->faint : r.value != r.def ? P->accent : P->text, false, StringAlignmentCenter, StringAlignmentCenter);
      if (!off && r.value != r.def) {
        RectF rr(tx + tw - Sf(20), ty + Sf(6), Sf(20), Sf(20));
        Hit hr;
        hr.r = rr;
        hr.k = H_RESET;
        hr.a = tr;
        const int rh_i = AddHit(hr);
        Txt(g, L"↺", F.glyph.get(), rr, Hovered(rh_i) ? P->text : P->dim, false, StringAlignmentCenter, StringAlignmentCenter);
      }
    }
    ty += rh + Sf(2);
    // why it is grey, when the card above doesn't say so already
    if (const pstf::Blocker why = BlockedRow(t.id); !why.id.empty() && why.id != id && why.text != block.text) {
      if (g) Txt(g, W(why.text) + L".", F.sm.get(), RectF(tx, ty - Sf(6), tw, Sf(20)), P->warn, false);
      ty += Sf(16);
    }
  }

  // sub switches
  if (!f.subs.empty()) {
    ty += Sf(2);
    for (const SubKey& sk : f.subs) ty += SubSwitch(g, sk, tx, ty, tw);
    ty += Sf(6);
  }

  if (pstf::foe::HasTable(f.id)) {
    ty += Sf(8);
    ty += FoeTable(g, tx, ty, tw, on) + Sf(10);
  }

  // samples + details
  {
    const auto samples = SplitSamples(f.sample);
    float bx = tx;
    const float bh2 = Sf(30);
    bool any = false;
    for (const std::string& s : samples) {
      const std::wstring lb = SampleLabel(s);
      const float bw = TextW(lb, F.semi.get()) + Sf(28);
      if (g) {
        RectF br(bx, ty, bw, bh2);
        Hit h;
        h.r = br;
        h.k = H_SAMPLE;
        h.s = s;
        const int hi = AddHit(h);
        Button(g, br, lb, 0, Hovered(hi));
      }
      bx += bw + Sf(8);
      any = true;
    }
    {
      const std::wstring dl = Tw(T::win_details);
      const float dw = TextW(dl, F.sm.get()) + Sf(8);
      if (g) {
        RectF dr(bx, ty, dw, bh2);
        Hit h;
        h.r = dr;
        h.k = H_DETAILS;
        h.s = id;
        const int hi = AddHit(h);
        Txt(g, dl, F.sm.get(), dr, Hovered(hi) ? P->text : P->accent, false, StringAlignmentNear, StringAlignmentCenter);
      }
      any = true;
    }
    if (any) ty += bh2;
  }

  const float h = std::max(ty - y + pad - Sf(6), m ? mh + 2 * pad : 0.f);
  return h;
}

// The card background has to go under the content: measure first, paint the background, then the content.
float DrawFeature(Graphics* g, const Feature& f, float x, float y, float w, float force_h = 0) {
  const float h = std::max(RunFeature(nullptr, f, x, y, w), force_h);
  if (!g) return h;
  FillRR(g, RectF(x, y, w, h), Sf(12), P->card);
  StrokeRR(g, RectF(x, y, w, h), Sf(12), FeatureDirty(f) ? P->accent : P->border, 1, FeatureDirty(f) ? 150 : 255);
  Media* m = MediaFor(f);
  RunFeature(g, f, x, y, w);
  if (m) {
    PaintMedia(g, *m, f.media, RectF(x + Sf(18), y + Sf(18), Sf(300), Sf(300) * 9 / 16), f.id);
  }
  return h;
}

// A plain ini row (Advanced / search): a short name, what it does in plain words, and the ini comment
// behind "Technical note" (rows without a plain text show the ini comment, clamped to two lines).
float DrawRow(Graphics* g, int ri, float x, float y, float w, float force_h = 0) {
  Row& r = g_rows[ri];
  const pstf::RowInfo* inf = pstf::FindRowInfo(r.Id());
  const float pad = Sf(16);
  const float ctl_w = r.kind == pstf::IniKind::Bool ? Sf(46) : Sf(150);
  const float tw = w - 2 * pad - ctl_w - Sf(16);
  const std::wstring label = inf ? W(inf->label) : W(r.key);
  const std::wstring simple = inf && *inf->simple ? W(inf->simple) : L"";
  const std::wstring tech = W(r.help);
  const bool has_tech = !simple.empty() && !tech.empty();
  const std::wstring body = simple.empty() ? tech : simple;
  const bool open = g_open.count(r.Id()) > 0;
  const float line = LineH(F.sm.get());
  float hh = TextH(body, F.sm.get(), tw);
  const bool clamp = simple.empty() && !open && hh > line * 2.1f;
  if (clamp) hh = line * 2;
  const float link_h = has_tech ? Sf(24) : 0;
  const float tech_h = has_tech && open ? TextH(tech, F.sm.get(), tw - Sf(14)) + Sf(10) : 0;
  const pstf::Blocker block = BlockedRow(r.Id());
  const float block_h = block.id.empty() ? 0 : Sf(22);
  const float h = pad + Sf(22) + hh + (hh > 0 ? Sf(4) : 0) + block_h + link_h + tech_h + pad - Sf(4);
  if (!g) return std::max(h, Sf(66));
  const float H = std::max({h, Sf(66), force_h});
  FillRR(g, RectF(x, y, w, H), Sf(10), P->card);
  StrokeRR(g, RectF(x, y, w, H), Sf(10), RowDirty(ri) ? P->accent : P->border, 1, RowDirty(ri) ? 150 : 255);
  Txt(g, label, F.semi.get(), RectF(x + pad, y + pad - Sf(2), tw, Sf(22)), P->text, false);
  float kx = x + pad + TextW(label, F.semi.get()) + Sf(10);
  const std::wstring idt = W(r.lua_section.empty() ? r.Id() : r.key);
  if (inf && kx + TextW(idt, F.sm.get()) < x + pad + tw) {
    Txt(g, idt, F.sm.get(), RectF(kx, y + pad - Sf(1), tw, Sf(22)), P->faint, false);
    kx += TextW(idt, F.sm.get()) + Sf(10);
  }
  const bool differs = r.value != r.def;
  if (differs && kx + Sf(80) < x + pad + tw) Pill(g, kx, y + pad - Sf(1), Tw(T::win_changed), P->warn);
  float ty = y + pad + Sf(22);
  if (hh > 0) {
    auto fmt = NewFmt(true);
    fmt->SetTrimming(StringTrimmingEllipsisWord);
    SolidBrush b(C(simple.empty() ? P->dim : P->text, simple.empty() ? 255 : 215));
    g->DrawString(body.c_str(), -1, F.sm.get(), RectF(x + pad, ty, tw, hh + (clamp ? 0.f : 2.f)), fmt.get(), &b);
    if (clamp || (open && simple.empty())) {  // the help text opens/closes on a click
      Hit h;
      h.r = RectF(x + pad, ty, tw, std::max(hh, line));
      h.k = H_MORE;
      h.s = r.Id();
      AddHit(h);
    }
    ty += hh + Sf(4);
  }
  if (block_h > 0) {
    Txt(g, W(block.text) + L".", F.sm.get(), RectF(x + pad, ty, tw, block_h), P->warn, false);
    ty += block_h;
  }
  if (has_tech) {
    const std::wstring lk = (open ? L"▾  " : L"▸  ") + Tw(T::win_tech_note);
    RectF lr(x + pad, ty, TextW(lk, F.sm.get()) + Sf(8), Sf(22));
    Hit h;
    h.r = lr;
    h.k = H_MORE;
    h.s = r.Id();
    const int hi = AddHit(h);
    Txt(g, lk, F.sm.get(), lr, Hovered(hi) ? P->text : P->accent, false, StringAlignmentNear, StringAlignmentCenter);
    ty += link_h;
    if (open) {
      Pen bar(C(P->border), Sf(2));
      g->DrawLine(&bar, x + pad + Sf(2), ty, x + pad + Sf(2), ty + tech_h - Sf(10));
      Txt(g, tech, F.sm.get(), RectF(x + pad + Sf(14), ty, tw - Sf(14), tech_h), P->dim);
    }
  }
  const bool enabled = r.available && block.id.empty();
  if (r.kind == pstf::IniKind::Bool) {
    RectF sr(x + w - pad - ctl_w, y + pad, ctl_w, Sf(26));
    Hit h;
    h.r = sr;
    h.k = H_TOGGLE;
    h.a = ri;
    h.enabled = enabled;
    const int hi = AddHit(h);
    Switch(g, sr, r.value == "1", enabled, Hovered(hi));
  } else {
    RectF vr(x + w - pad - ctl_w, y + pad - Sf(2), ctl_w - (differs ? Sf(24) : 0), Sf(30));
    Hit h;
    h.r = vr;
    h.k = H_VALUE;
    h.a = ri;
    h.lo = -1e9;
    h.hi = 1e9;
    const int hi = enabled ? AddHit(h) : -2;
    FillRR(g, vr, Sf(6), Hovered(hi) ? P->hover : P->bg);
    StrokeRR(g, vr, Sf(6), P->border);
    Txt(g, r.value.empty() ? Tw(T::win_empty) : W(r.value), F.sm.get(), RectF(vr.X + Sf(8), vr.Y, vr.Width - Sf(16), vr.Height),
        !enabled ? P->faint : differs ? P->accent : P->text, false, StringAlignmentCenter, StringAlignmentCenter);
    if (differs && enabled) {
      RectF rr(x + w - pad - Sf(20), vr.Y + Sf(5), Sf(20), Sf(20));
      Hit hr;
      hr.r = rr;
      hr.k = H_RESET;
      hr.a = ri;
      const int hri = AddHit(hr);
      Txt(g, L"↺", F.glyph.get(), rr, Hovered(hri) ? P->text : P->dim, false, StringAlignmentCenter, StringAlignmentCenter);
    }
  }
  return H;
}

// The Advanced header at the end of a page: click to show or hide the page's extra rows.
float DrawAdvHead(Graphics* g, const Item& it, float x, float y, float w) {
  const float pad = Sf(16);
  const bool open = g_open.count(it.url) > 0;
  const float h2 = TextH(it.text2, F.sm.get(), w - 2 * pad - Sf(30));
  const float h = pad + Sf(24) + h2 + pad - Sf(2);
  if (!g) return h;
  Hit hh;
  hh.r = RectF(x, y, w, h);
  hh.k = H_ADV;
  hh.s = it.url;
  const int hi = AddHit(hh);
  FillRR(g, RectF(x, y, w, h), Sf(12), Hovered(hi) ? P->hover : P->side);
  StrokeRR(g, RectF(x, y, w, h), Sf(12), P->border);
  Txt(g, open ? L"▾" : L"▸", F.glyph.get(), RectF(x + pad, y + pad - Sf(2), Sf(20), Sf(24)), P->accent, false);
  Txt(g, it.text + (open ? std::wstring() : Tw(T::win_click_to_show)), F.title.get(), RectF(x + pad + Sf(26), y + pad - Sf(2), w, Sf(24)), P->text, false);
  Txt(g, it.text2, F.sm.get(), RectF(x + pad + Sf(26), y + pad + Sf(24), w - 2 * pad - Sf(30), h2), P->dim);
  return h;
}

float DrawTitle(Graphics* g, const Item& it, float x, float y, float w) {
  const float h1 = TextH(it.text, F.page.get(), w), h2 = TextH(it.text2, F.body.get(), w);
  if (g) {
    Txt(g, it.text, F.page.get(), RectF(x, y, w, h1), P->text);
    Txt(g, it.text2, F.body.get(), RectF(x, y + h1 + Sf(4), w, h2), P->dim);
  }
  return h1 + Sf(4) + h2 + Sf(8);
}

float DrawSection(Graphics* g, const Item& it, float x, float y, float w) {
  if (g) {
    Txt(g, it.text, F.semi.get(), RectF(x + Sf(4), y + Sf(14), w, Sf(24)), P->accent, false);
    Pen p(C(P->border), 1);
    g->DrawLine(&p, x, y + Sf(40), x + w, y + Sf(40));
  }
  return Sf(46);
}

float DrawBanner(Graphics* g, const Item& it, float x, float y, float w) {
  const float pad = Sf(16);
  const float h1 = it.text2.empty() ? 0 : TextH(it.text, F.semi.get(), w - 2 * pad);
  const float h2 = TextH(it.text2.empty() ? it.text : it.text2, F.sm.get(), w - 2 * pad);
  const float bth = it.url.empty() ? 0 : Sf(36);
  const float h = pad * 2 + h1 + (h1 ? Sf(4) : 0) + h2 + bth;
  if (g) {
    FillRR(g, RectF(x, y, w, h), Sf(12), P->warn_bg);
    StrokeRR(g, RectF(x, y, w, h), Sf(12), P->warn, 1, 140);
    float ty = y + pad;
    if (h1) {
      Txt(g, it.text, F.semi.get(), RectF(x + pad, ty, w - 2 * pad, h1), P->warn);
      ty += h1 + Sf(4);
    }
    Txt(g, it.text2.empty() ? it.text : it.text2, F.sm.get(), RectF(x + pad, ty, w - 2 * pad, h2), P->text);
    if (!it.url.empty()) {
      const std::wstring lk = Tw(T::win_get_voice);
      RectF br(x + pad, ty + h2 + Sf(8), TextW(lk, F.semi.get()) + Sf(28), Sf(28));
      Hit hh;
      hh.r = br;
      hh.k = H_LINK;
      hh.s = it.url;
      const int hi = AddHit(hh);
      Button(g, br, lk, 1, Hovered(hi));
    }
  }
  return h;
}

// ---- updates ------------------------------------------------------------------------------------
bool g_upd_install = false;  // "Update now" was clicked: install as soon as the download is unpacked

bool UpdateBandShown() {
  const upd::Status u = upd::Get();
  switch (u.state) {
    case upd::State::Available:
    case upd::State::Downloading:
    case upd::State::Ready:
    case upd::State::Installing: return true;
    case upd::State::Failed: return u.manual || !u.rel.asset_url.empty();
    default: return false;
  }
}

float DrawUpdate(Graphics* g, float x, float y, float w) {
  const upd::Status u = upd::Get();
  const std::wstring tag = W(u.rel.tag), have = W(upd::Version());
  std::wstring t;
  struct B { std::wstring label; HitKind k; int style; };
  std::vector<B> btns;
  float share = -1;  // download progress bar
  const bool has_notes = u.notes && !u.notes->empty();
  switch (u.state) {
    case upd::State::Available:
      t = Twf(T::win_upd_out, {N(tag), N(have)});
      btns = {{Tw(T::win_upd_notes), H_UPD_NOTES, 0}, {Tw(T::win_upd_later), H_UPD_LATER, 0}, {Tw(T::win_upd_now), H_UPD_GO, 1}};
      break;
    case upd::State::Downloading:
      t = Twf(T::win_upd_downloading, {N(tag)});
      share = u.total > 0 ? std::clamp(static_cast<float>(u.got) / static_cast<float>(u.total), 0.f, 1.f) : 0.f;
      if (has_notes) btns = {{Tw(T::win_upd_notes), H_UPD_NOTES, 0}};  // something to read meanwhile
      break;
    case upd::State::Ready:
      t = Twf(upd::GameRunning() ? T::win_upd_downloaded_close : T::win_upd_downloaded, {N(tag)});
      btns = {{Tw(T::win_upd_later), H_UPD_LATER, 0}, {Tw(T::win_upd_install), H_UPD_GO, 1}};
      if (has_notes) btns.insert(btns.begin(), {Tw(T::win_upd_notes), H_UPD_NOTES, 0});
      break;
    case upd::State::Installing: t = Twf(T::win_upd_installing, {N(tag)}); break;
    default:
      t = Twf(T::win_upd_failed, {N(u.error)});
      btns = {{Tw(T::win_upd_hide), H_UPD_LATER, 0}};
      if (!u.rel.asset_url.empty()) btns.push_back({Tw(T::win_upd_retry), H_UPD_GO, 1});
      break;
  }
  const float pad = Sf(16), bw = Sf(112), bh = Sf(34), gap = Sf(10);
  const float btn_w = btns.empty() ? 0 : btns.size() * bw + (btns.size() - 1) * gap + gap;
  const float tw = w - 2 * pad - btn_w;
  const float th = TextH(t, F.body.get(), tw);
  // a short list of what changed; the "What's new" button opens all of it
  std::vector<std::wstring> news;
  if (has_notes && (u.state == upd::State::Available || u.state == upd::State::Downloading || u.state == upd::State::Ready)) {
    size_t more = 0;
    for (const std::string& s : pstf::NotesPreview(*u.notes, 4, &more)) news.push_back(L"•  " + W(s));
    if (more) news.push_back(Twf(T::win_upd_more, {std::to_string(more)}));
  }
  const float nl = LineH(F.sm.get()) + Sf(4), news_h = news.empty() ? 0 : Sf(8) + news.size() * nl;
  const float h = std::max(th, bh) + 2 * pad + news_h + (share >= 0 ? Sf(14) : 0);
  if (!g) return h;
  const bool bad = u.state == upd::State::Failed;
  FillRR(g, RectF(x, y, w, h), Sf(12), bad ? P->warn_bg : P->card);
  StrokeRR(g, RectF(x, y, w, h), Sf(12), bad ? P->warn : P->accent, 1.5f, 200);
  const float row = y + pad + (std::max(th, bh) - th) / 2;
  Txt(g, t, F.body.get(), RectF(x + pad, row, tw, th), bad ? P->warn : P->text);
  for (size_t i = 0; i < news.size(); ++i)
    Txt(g, news[i], F.sm.get(), RectF(x + pad, y + pad + std::max(th, bh) + Sf(8) + i * nl, w - 2 * pad, nl), P->dim, false);
  float bx = x + w - pad - bw;
  for (auto it = btns.rbegin(); it != btns.rend(); ++it, bx -= bw + gap) {
    Hit hh;
    hh.r = RectF(bx, y + pad + (std::max(th, bh) - bh) / 2, bw, bh);
    hh.k = it->k;
    const int hi = AddHit(hh);
    Button(g, hh.r, it->label, it->style, Hovered(hi));
  }
  if (share >= 0) {
    const RectF bar(x + pad, y + h - pad - Sf(6), w - 2 * pad, Sf(6));
    FillRR(g, bar, Sf(3), P->track);
    if (share > 0) FillRR(g, RectF(bar.X, bar.Y, bar.Width * share, bar.Height), Sf(3), P->accent);
  }
  return h;
}

// A recommendation this build changed (core/rec_changes.h): take it (saved with Save, like any change) or keep yours.
float DrawRec(Graphics* g, const Item& it, float x, float y, float w) {
  const float pad = Sf(16), bw = Sf(112), bh = Sf(34), gap = Sf(10);
  const float tw = w - 2 * pad - 2 * (bw + gap);
  const float h1 = TextH(it.text, F.semi.get(), tw), h2 = TextH(it.text2, F.sm.get(), tw), th = h1 + Sf(2) + h2;
  const float h = std::max(th, bh) + 2 * pad;
  if (!g) return h;
  FillRR(g, RectF(x, y, w, h), Sf(12), P->card);
  StrokeRR(g, RectF(x, y, w, h), Sf(12), P->accent, 1.5f, 200);
  const float ty = y + (h - th) / 2;
  Txt(g, it.text, F.semi.get(), RectF(x + pad, ty, tw, h1), P->text);
  Txt(g, it.text2, F.sm.get(), RectF(x + pad, ty + h1 + Sf(2), tw, h2), P->dim);
  for (int i = 0; i < 2; ++i) {
    Hit hh;
    hh.r = RectF(x + w - pad - bw - (i ? 0 : bw + gap), y + (h - bh) / 2, bw, bh);
    hh.k = i ? H_REC_USE : H_REC_KEEP;
    hh.a = it.row;
    hh.s = it.url;
    const int hi = AddHit(hh);
    Button(g, hh.r, Tw(i ? T::change_use : T::change_keep), i, Hovered(hi));
  }
  return h;
}

float DrawWarn(Graphics* g, float x, float y, float w) {
  std::wstring t;
  for (const std::string& s : CurrentWarnings()) t += (t.empty() ? L"" : L"\n") + std::wstring(L"⚠  ") + W(s);
  const float pad = Sf(16), th = TextH(t, F.sm.get(), w - 2 * pad), h = th + 2 * pad;
  if (g) {
    FillRR(g, RectF(x, y, w, h), Sf(12), P->warn_bg);
    StrokeRR(g, RectF(x, y, w, h), Sf(12), P->warn, 1, 160);
    Txt(g, t, F.sm.get(), RectF(x + pad, y + pad, w - 2 * pad, th), P->warn);
  }
  return h;
}

// Start page: the presets (core/presets.h). "Use" sets every option the preset names in the window; Save keeps them,
// like any other change, and each option can still be changed by hand afterwards.
float DrawPresets(Graphics* g, float x, float y, float w) {
  const float pad = Sf(20), iw = w - 2 * pad, bw = Sf(120), tw2 = iw - bw - Sf(150);
  const std::vector<pstf::Preset>& ps = pstf::Presets();
  const std::wstring head = Tw(T::preset_head), intro = Tw(T::preset_intro);
  const float h_head = TextH(head, F.title.get(), iw), h_intro = TextH(intro, F.body.get(), iw);
  std::vector<bool> active(ps.size());
  std::vector<float> row_h(ps.size());
  bool any = false;
  for (size_t i = 0; i < ps.size(); ++i) {
    active[i] = pstf::PresetActive(ps[i], g_entries, RowValue);
    any = any || active[i];
    row_h[i] = std::max(Sf(58), Sf(30) + TextH(W(pstf::PresetBlurb(ps[i])), F.sm.get(), tw2) + Sf(10));
  }
  const std::wstring custom = any ? L"" : Tw(T::preset_custom);
  const float h_custom = any ? 0 : TextH(custom, F.sm.get(), iw) + Sf(12);
  float h = pad + h_head + Sf(4) + h_intro + Sf(14) + h_custom + pad - Sf(6);
  for (float rh : row_h) h += rh;
  if (!g) return h;
  FillRR(g, RectF(x, y, w, h), Sf(12), P->card);
  StrokeRR(g, RectF(x, y, w, h), Sf(12), P->border);
  float ty = y + pad;
  Txt(g, head, F.title.get(), RectF(x + pad, ty, iw, h_head), P->text);
  ty += h_head + Sf(4);
  Txt(g, intro, F.body.get(), RectF(x + pad, ty, iw, h_intro), P->dim);
  ty += h_intro + Sf(14);
  for (size_t i = 0; i < ps.size(); ++i) {
    Pen sep(C(P->border), 1);
    g->DrawLine(&sep, x + pad, ty, x + w - pad, ty);
    Txt(g, W(pstf::PresetTitle(ps[i])), F.semi.get(), RectF(x + pad, ty + Sf(8), tw2, Sf(22)), P->text, false);
    Txt(g, W(pstf::PresetBlurb(ps[i])), F.sm.get(), RectF(x + pad, ty + Sf(30), tw2, row_h[i] - Sf(34)), P->dim);
    if (ps[i] == pstf::Preset::Recommended)
      Pill(g, x + w - pad - bw - Sf(140), ty + (row_h[i] - Sf(20)) / 2, W(pstf::Tx(T::badge_recommended)), P->good);
    const RectF br(x + w - pad - bw, ty + (row_h[i] - Sf(34)) / 2, bw, Sf(34));
    if (active[i]) {
      Txt(g, L"✔  " + Tw(T::preset_in_use), F.semi.get(), br, P->good, false, StringAlignmentCenter, StringAlignmentCenter);
    } else {
      Hit hh;
      hh.r = br;
      hh.k = H_PRESET;
      hh.a = static_cast<int>(i);
      const int hi = AddHit(hh);
      Button(g, br, Tw(T::preset_use), ps[i] == pstf::Preset::Recommended ? 1 : 0, Hovered(hi));
    }
    ty += row_h[i];
  }
  if (!any) {
    Pen sep(C(P->border), 1);
    g->DrawLine(&sep, x + pad, ty, x + w - pad, ty);
    Txt(g, custom, F.sm.get(), RectF(x + pad, ty + Sf(10), iw, h_custom - Sf(10)), P->warn);
  }
  return h;
}

// Start page: the four engine/controls recommendations.
float DrawSetup(Graphics* g, float x, float y, float w) {
  const float pad = Sf(20);
  struct Line { std::wstring title, blurb; std::string id; bool wasd; };
  const Line lines[] = {
      {Tw(T::win_setup_wasd), Tw(T::win_setup_wasd_text), "action:wasd", true},
      {Tw(T::win_setup_run), Tw(T::win_setup_run_text), "lua:Game Options/Always Run", false},
      {Tw(T::win_setup_cosmetic), Tw(T::win_setup_cosmetic_text), "lua:Program Options/Disable Cosmetic Attacks", false},
      {Tw(T::win_setup_footsteps), Tw(T::win_setup_footsteps_text), "lua:Game Options/Disable Foot Steps During Combat", false},
  };
  const std::wstring head = g_first_run ? Tw(T::win_setup_welcome) : Tw(T::win_setup_head);
  const std::wstring intro = g_lua_found ? Tw(T::win_setup_intro) : Tw(T::win_setup_no_lua);
  const float iw = w - 2 * pad;
  const float h_head = TextH(head, F.title.get(), iw), h_intro = TextH(intro, F.body.get(), iw);
  float h = pad + h_head + Sf(4) + h_intro + Sf(14);
  const float row_h = Sf(58);
  h += row_h * static_cast<float>(std::size(lines)) + Sf(12) + Sf(40) + pad - Sf(6);
  if (!g) return h;
  FillRR(g, RectF(x, y, w, h), Sf(12), P->card);
  StrokeRR(g, RectF(x, y, w, h), Sf(12), g_first_run ? P->accent : P->border, g_first_run ? 2.f : 1.f, g_first_run ? 200 : 255);
  float ty = y + pad;
  Txt(g, head, F.title.get(), RectF(x + pad, ty, iw, h_head), P->text);
  ty += h_head + Sf(4);
  Txt(g, intro, F.body.get(), RectF(x + pad, ty, iw, h_intro), P->dim);
  ty += h_intro + Sf(14);
  bool all = true;
  for (const Line& l : lines) {
    Pen sep(C(P->border), 1);
    g->DrawLine(&sep, x + pad, ty, x + w - pad, ty);
    const int ri = l.wasd ? -1 : RowOf(l.id);
    const bool on = l.wasd ? g_wasd_want : (ri >= 0 && g_rows[ri].value == g_rows[ri].def);  // as we suggest it, also for a "Disable .." we want off
    all &= on;
    const float tw2 = iw - Sf(46) - Sf(130);
    Txt(g, l.title, F.semi.get(), RectF(x + pad, ty + Sf(8), tw2, Sf(22)), P->text, false);
    Txt(g, l.blurb, F.sm.get(), RectF(x + pad, ty + Sf(28), tw2 + Sf(60), Sf(28)), P->dim, false);
    const float px = x + w - pad - Sf(46) - Sf(120);
    Pill(g, px, ty + (row_h - Sf(20)) / 2, on ? W(pstf::Tx(T::badge_recommended)) : Tw(T::win_not_set), on ? P->good : P->warn);
    RectF sr(x + w - pad - Sf(46), ty + (row_h - Sf(26)) / 2, Sf(46), Sf(26));
    Hit h;
    h.r = sr;
    h.k = l.wasd ? H_WASD : H_TOGGLE;
    h.a = ri;
    h.enabled = g_lua_found;
    const int hi = AddHit(h);
    Switch(g, sr, on, g_lua_found, Hovered(hi));
    ty += row_h;
  }
  Pen sep(C(P->border), 1);
  g->DrawLine(&sep, x + pad, ty, x + w - pad, ty);
  ty += Sf(12);
  RectF ab(x + pad, ty, Sf(220), Sf(34));
  Hit ha;
  ha.r = ab;
  ha.k = H_APPLY_REC;
  ha.enabled = g_lua_found;
  const int hi = AddHit(ha);
  Button(g, ab, all ? Tw(T::win_all_set) : Tw(T::win_use_setup), 1, Hovered(hi) && !all, g_lua_found && !all);
  if (!g_lua_found) {
    RectF fb(x + pad + Sf(232), ty, Sf(170), Sf(34));
    Hit hf;
    hf.r = fb;
    hf.k = H_PICK_LUA;
    const int hif = AddHit(hf);
    Button(g, fb, Tw(T::win_find_lua), 0, Hovered(hif));
  }
  if (g_first_run) {
    RectF sb(x + pad + Sf(232), ty, Sf(120), Sf(34));
    Hit h2;
    h2.r = sb;
    h2.k = H_SKIP;
    const int hi2 = AddHit(h2);
    Button(g, sb, Tw(T::win_not_now), 0, Hovered(hi2));
  }
  return h;
}

float DrawInstall(Graphics* g, float x, float y, float w) {
  const float pad = Sf(20), row_h = Sf(50);
  struct R { int state; std::wstring name, detail; std::string url; std::wstring link; };  // 1 ok, 0 missing, 2 warn
  std::vector<R> rows;
  {
    R r{1, Tw(T::win_inst_game), Tw(T::win_inst_game_ok), "", L""};
    if (g_inst.exe != pstf::ExeKind::Supported) {
      r.state = 2;
      r.detail = Tw(T::win_inst_game_bad);
    }
    rows.push_back(r);
  }
  {
    std::wstring have, miss;
    auto note = [&](int n, T nm) {
      std::wstring& to = n > 0 ? have : miss;
      to = to.empty() ? Tw(nm) : Twf(T::win_list, {N(to), pstf::Tx(nm)});
    };
    note(g_inst.hd_areas, T::win_hd_areas);
    note(g_inst.hd_sprites, T::win_hd_creatures);
    note(g_inst.hd_effects, T::win_hd_effects);
    note(g_inst.hd_anims, T::win_hd_anims);
    note(g_inst.hd_portraits, T::win_hd_portraits);
    R r{miss.empty() ? 1 : 0, Tw(T::win_inst_hd), L"", kUrlHd, Tw(T::win_get_hd)};
    r.detail = have.empty() ? Tw(T::win_inst_hd_none)
                            : miss.empty() ? Twf(T::win_inst_found, {N(have)}) : Twf(T::win_inst_found_missing, {N(have), N(miss)});
    if (miss.empty()) r.url.clear();
    rows.push_back(r);
  }
  {
    R r{g_inst.baked > 0 ? 1 : 0, Tw(T::win_inst_light), L"", kUrlHd, Tw(T::win_get_light)};
    r.detail = g_inst.baked > 0 ? Twf(T::win_inst_light_n, {std::to_string(g_inst.baked)}) : Tw(T::win_inst_light_none);
    if (g_inst.baked > 0) r.url.clear();
    rows.push_back(r);
  }
  {
    R r{g_inst.voice_files > 0 ? 1 : 0, Tw(T::win_inst_voice), L"", kUrlVoice, Tw(T::win_get_voice)};
    r.detail = g_inst.voice_files > 0 ? Tw(T::win_inst_voice_ok) : Tw(T::win_inst_voice_none);
    if (g_inst.voice_files > 0) r.url.clear();
    rows.push_back(r);
  }
  if (g_inst.eeex) rows.push_back({2, Tw(T::win_inst_loaders), Tw(T::win_inst_loaders_text), "", L""});
  rows.push_back({g_lua_found ? 1 : 2, Tw(T::win_inst_settings),
                  g_lua_found ? Twf(T::win_inst_lua_at, {N(g_lua)}) : Tw(T::win_no_lua),
                  "", L""});
  const float title_h = Sf(28);
  const float h = pad + title_h + rows.size() * row_h + pad - Sf(6);
  if (!g) return h;
  FillRR(g, RectF(x, y, w, h), Sf(12), P->card);
  StrokeRR(g, RectF(x, y, w, h), Sf(12), P->border);
  Txt(g, Tw(T::win_inst_check), F.title.get(), RectF(x + pad, y + pad, w - 2 * pad, title_h), P->text, false);
  {
    const std::wstring rl = Tw(T::win_check_again);
    const float rw = TextW(rl, F.semi.get()) + Sf(28);
    RectF rb(x + w - pad - rw, y + pad - Sf(4), rw, Sf(30));
    Hit h;
    h.r = rb;
    h.k = H_RECHECK;
    const int hi = AddHit(h);
    Button(g, rb, rl, 0, Hovered(hi));
    const std::wstring when = g_inst_time.empty() ? L"" : Twf(T::win_checked_at, {g_inst_time});
    Txt(g, when, F.sm.get(), RectF(x + pad + Sf(130), y + pad, w - 2 * pad - Sf(130) - rw - Sf(14), title_h), P->faint, false,
        StringAlignmentFar, StringAlignmentCenter);
  }
  float ty = y + pad + title_h;
  for (const R& r : rows) {
    Pen sep(C(P->border), 1);
    g->DrawLine(&sep, x + pad, ty, x + w - pad, ty);
    const DWORD col = r.state == 1 ? P->good : r.state == 2 ? P->warn : P->faint;
    Txt(g, r.state == 1 ? L"✔" : r.state == 2 ? L"⚠" : L"–", F.glyph.get(), RectF(x + pad, ty, Sf(26), row_h), col, false,
        StringAlignmentCenter, StringAlignmentCenter);
    const float lw = r.url.empty() ? 0 : TextW(r.link, F.semi.get()) + Sf(40);
    Txt(g, r.name, F.semi.get(), RectF(x + pad + Sf(36), ty + Sf(6), w - 2 * pad - Sf(40) - lw, Sf(22)), P->text, false);
    Txt(g, r.detail, F.sm.get(), RectF(x + pad + Sf(36), ty + Sf(26), w - 2 * pad - Sf(40) - lw, Sf(22)), P->dim, false);
    if (!r.url.empty()) {
      RectF br(x + w - pad - lw + Sf(12), ty + (row_h - Sf(30)) / 2, lw - Sf(12), Sf(30));
      Hit h;
      h.r = br;
      h.k = H_LINK;
      h.s = r.url;
      const int hi = AddHit(h);
      Button(g, br, r.link, 0, Hovered(hi));
    }
    ty += row_h;
  }
  return h;
}

float ItemH(const Item& it, float w) {
  switch (it.t) {
    case IT::Update: return DrawUpdate(nullptr, 0, 0, w);
    case IT::Rec: return DrawRec(nullptr, it, 0, 0, w);
    case IT::Warn: return DrawWarn(nullptr, 0, 0, w);
    case IT::Title: return DrawTitle(nullptr, it, 0, 0, w);
    case IT::Feature: return DrawFeature(nullptr, *it.f, 0, 0, w);
    case IT::Presets: return DrawPresets(nullptr, 0, 0, w);
    case IT::Setup: return DrawSetup(nullptr, 0, 0, w);
    case IT::Install: return DrawInstall(nullptr, 0, 0, w);
    case IT::Section: return DrawSection(nullptr, it, 0, 0, w);
    case IT::Row: return DrawRow(nullptr, it.row, 0, 0, w);
    case IT::Banner: return DrawBanner(nullptr, it, 0, 0, w);
    case IT::AdvHead: return DrawAdvHead(nullptr, it, 0, 0, w);
  }
  return 0;
}

bool Wide(const Item& it) { return it.t == IT::Feature || it.t == IT::Row; }

void DoLayout() {
  if (!g_layout_dirty) return;
  g_layout_dirty = false;
  BuildItems();
  const float cw = Content_W();
  const bool two = cw >= Sf(1500);  // a big window: cards in two columns
  const float gap = Sf(14), colw = (cw - gap) / 2;
  float y = Sf(26);
  for (size_t i = 0; i < g_items.size();) {
    Item& a = g_items[i];
    const float after = (a.t == IT::Title || a.t == IT::Section) ? Sf(6) : Sf(14);
    if (a.t == IT::AdvHead) y += Sf(10);  // a little room above the page's Advanced part
    if (!(two && Wide(a))) {
      a.x = 0, a.w = cw, a.y = y, a.h = ItemH(a, cw);
      y += a.h + after;
      ++i;
      continue;
    }
    a.x = 0, a.w = colw, a.y = y, a.h = ItemH(a, colw);
    float rh = a.h;
    if (i + 1 < g_items.size() && Wide(g_items[i + 1])) {
      Item& b = g_items[i + 1];
      b.x = colw + gap, b.w = colw, b.y = y, b.h = ItemH(b, colw);
      rh = std::max(rh, b.h);
      b.h = rh;
      ++i;
    }
    a.h = rh;
    y += rh + after;
    ++i;
  }
  g_content_h = y + Sf(10);
}

// ---- window geometry -------------------------------------------------------------------------
RECT Client() {
  RECT rc;
  GetClientRect(g_wnd, &rc);
  return rc;
}
RectF ContentRect() {
  RECT rc = Client();
  return RectF(Sf(236), Sf(64), static_cast<float>(rc.right) - Sf(236), static_cast<float>(rc.bottom) - Sf(64) - Sf(64));
}
float MaxScroll() { return std::max(0.f, g_content_h - ContentRect().Height); }
RectF ScrollTrack() {
  const RectF cr = ContentRect();
  return RectF(cr.GetRight() - Sf(18), cr.Y, Sf(18), cr.Height);
}
RectF ScrollThumb() {
  const RectF tr = ScrollTrack();
  const float th = std::max(Sf(40), tr.Height * tr.Height / std::max(g_content_h, tr.Height));
  const float max = MaxScroll();
  return RectF(tr.X, tr.Y + (tr.Height - th) * (max > 0 ? g_scroll / max : 0.f), tr.Width, th);
}
void ScrollFromMouse(float my) {
  const RectF tr = ScrollTrack(), th = ScrollThumb();
  const float span = tr.Height - th.Height;
  if (span <= 0) return;
  const float v = std::clamp((my - g_sb_grab - tr.Y) / span, 0.f, 1.f) * MaxScroll();
  g_scroll = g_target = v;
}
void ClampScroll() {
  g_target = std::clamp(g_target, 0.f, MaxScroll());
  g_scroll = std::clamp(g_scroll, 0.f, MaxScroll());
}
void Redraw() { InvalidateRect(g_wnd, nullptr, FALSE); }
void Relayout() {
  g_layout_dirty = true;
  DoLayout();
  ClampScroll();
  Redraw();
}

void UpdateTitle() {
  SetWindowTextW(g_wnd, g_start_choice ? Tw(T::start_title).c_str() : (Tw(T::win_title) + (Dirty() ? L" *" : L"")).c_str());
}

// File dialog for Baldur.lua (Proton/Wine: the game's prefix is not this window's Documents). Starts in the folder
// we looked in last; under Wine the Linux files are on Z:.
void PickBaldurLua() {
  wchar_t file[2048] = L"Baldur.lua";
  std::wstring dir = g_lua.substr(0, g_lua.find_last_of(L"\\/"));
  if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES) dir.clear();
  OPENFILENAMEW of{sizeof(of)};
  of.hwndOwner = g_wnd;
  of.lpstrFilter = L"Baldur.lua\0Baldur.lua\0Lua files (*.lua)\0*.lua\0All files\0*.*\0";
  of.lpstrFile = file;
  of.nMaxFile = 2048;
  of.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str();
  const std::wstring pick_title = Tw(T::win_find_lua_title);
  of.lpstrTitle = pick_title.c_str();
  of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&of)) return;
  if (UseBaldurLua(file)) {
    g_status = Twf(T::win_using_lua, {N(g_lua)});
    if (UiGet("setup_done", "0") != "1") g_first_run = true, g_cat = 0;
  } else {
    g_status = Twf(T::win_cannot_read, {N(file)});
  }
  Relayout();
}

std::wstring StatusText() {
  if (!g_status.empty()) return g_status;
  if (!g_lua_found) return Tw(T::win_no_lua);
  if (Dirty()) return Tw(T::win_unsaved);
  if (GameRunning()) return Tw(T::win_game_running);
  return Tw(T::win_apply_next);
}

// ---- painting --------------------------------------------------------------------------------
void PaintNav(Graphics* g) {
  RECT rc = Client();
  SolidBrush sb(C(P->side));
  g->FillRectangle(&sb, 0.f, Sf(64), Sf(236), static_cast<float>(rc.bottom) - Sf(64));
  Pen edge(C(P->border), 1);
  g->DrawLine(&edge, Sf(236), Sf(64), Sf(236), static_cast<float>(rc.bottom));
  const auto& cats = pstf::Categories();
  float y = Sf(76);
  // a low window: closer rows, so the last page stays above the footer
  const float room = static_cast<float>(rc.bottom) - Sf(64) - y - Sf(22);
  const float pitch = std::clamp(std::floor(room / static_cast<float>(cats.size())), Sf(22), Sf(40));
  for (int i = 0; i < static_cast<int>(cats.size()); ++i) {
    const bool sel = i == g_cat && g_search_text.empty();
    RectF r(Sf(10), y, Sf(216), pitch - Sf(2));
    Hit h;
    h.r = r;
    h.k = H_NAV;
    h.a = i;
    h.fixed = true;
    const int hi = AddHit(h);
    if (sel) FillRR(g, r, Sf(8), P->card);
    else if (Hovered(hi)) FillRR(g, r, Sf(8), P->hover);
    if (sel) FillRR(g, RectF(r.X, r.Y + r.Height * 0.24f, Sf(3.5f), r.Height * 0.52f), Sf(2), P->accent);
    Txt(g, W(cats[i].title), sel ? F.semi.get() : F.body.get(), RectF(r.X + Sf(16), r.Y, r.Width - Sf(40), r.Height), sel ? P->text : P->dim,
        false, StringAlignmentNear, StringAlignmentCenter);
    if (CategoryDirty(cats[i].id)) {
      SolidBrush db(C(P->accent));
      g->FillEllipse(&db, r.GetRight() - Sf(20), r.Y + r.Height / 2 - Sf(4), Sf(8), Sf(8));
    }
    y += pitch;
    if (i == 0 || i == 11) {  // groups: start | features | game | advanced
      Pen sp(C(P->border), 1);
      g->DrawLine(&sp, Sf(20), y + Sf(4), Sf(216), y + Sf(4));
      y += Sf(10);
    }
  }
}

void PaintHeader(Graphics* g) {
  RECT rc = Client();
  SolidBrush hb(C(P->side));
  g->FillRectangle(&hb, 0.f, 0.f, static_cast<float>(rc.right), Sf(64));
  Pen edge(C(P->border), 1);
  g->DrawLine(&edge, 0.f, Sf(64) - 1, static_cast<float>(rc.right), Sf(64) - 1);
  if (g_logo) g->DrawImage(g_logo, Sf(18), Sf(14), Sf(36), Sf(36));
  Txt(g, W(pstf::Tx(T::panel_button)), F.title.get(), RectF(Sf(64), Sf(10), Sf(340), Sf(26)), P->text, false);
  Txt(g, W(upd::Version()), F.sm.get(), RectF(Sf(64), Sf(34), Sf(220), Sf(20)), P->accent, false);
  // theme button
  const std::wstring tl = g_theme_pref == "auto" ? L"◐  " + Tw(T::win_theme_auto) : g_theme_pref == "light" ? L"☀  " + Tw(T::win_theme_light) : L"☾  " + Tw(T::win_theme_dark);
  RectF tb(static_cast<float>(rc.right) - Sf(112), Sf(15), Sf(96), Sf(34));
  Hit h;
  h.r = tb;
  h.k = H_THEME;
  h.fixed = true;
  const int hi = AddHit(h);
  Button(g, tb, tl, 0, Hovered(hi));
  // search box background (the EDIT sits on it)
  RectF sr(static_cast<float>(rc.right) - Sf(112) - Sf(260), Sf(15), Sf(244), Sf(34));
  {  // update check, left of the search box (when there is room for it after the title)
    const upd::State us = upd::Get().state;
    const std::wstring ul = us == upd::State::Checking ? Tw(T::win_checking) : Tw(T::win_check_updates);
    RectF ub(sr.X - Sf(16) - Sf(160), Sf(15), Sf(160), Sf(34));
    if (ub.X > Sf(300)) {
      Hit uh;
      uh.r = ub;
      uh.k = H_UPD_CHECK;
      uh.fixed = true;
      uh.enabled = us != upd::State::Checking && us != upd::State::Downloading && us != upd::State::Installing;
      const int ui = AddHit(uh);
      Button(g, ub, ul, 0, Hovered(ui), uh.enabled);
    }
  }
  FillRR(g, sr, Sf(7), P->card);
  StrokeRR(g, sr, Sf(7), GetFocus() == g_search ? P->accent : P->border, 1);
  Txt(g, L"⌕", F.glyph.get(), RectF(sr.X + Sf(8), sr.Y, Sf(22), sr.Height), P->faint, false, StringAlignmentCenter, StringAlignmentCenter);
}

void PaintFooter(Graphics* g) {
  RECT rc = Client();
  const float fy = static_cast<float>(rc.bottom) - Sf(64);
  SolidBrush fb(C(P->side));
  g->FillRectangle(&fb, 0.f, fy, static_cast<float>(rc.right), Sf(64));
  Pen edge(C(P->border), 1);
  g->DrawLine(&edge, 0.f, fy, static_cast<float>(rc.right), fy);
  const float rw = static_cast<float>(rc.right);
  RectF close(rw - Sf(16) - Sf(96), fy + Sf(14), Sf(96), Sf(36));
  RectF save(close.X - Sf(10) - Sf(110), fy + Sf(14), Sf(110), Sf(36));
  RectF reset(save.X - Sf(10) - Sf(210), fy + Sf(14), Sf(210), Sf(36));
  Hit h;
  h.fixed = true;
  h.r = close;
  h.k = H_CLOSE;
  int hi = AddHit(h);
  Button(g, close, Tw(T::win_close), 0, Hovered(hi));
  h.r = save;
  h.k = H_SAVE;
  hi = AddHit(h);
  Button(g, save, Tw(T::win_save), 1, Hovered(hi), true);
  h.r = reset;
  h.k = H_PAGE_RESET;
  hi = AddHit(h);
  Button(g, reset, Tw(T::win_use_here), 0, Hovered(hi), g_search_text.empty() && g_cat != 0);
  Txt(g, StatusText(), F.sm.get(), RectF(Sf(18), fy, reset.X - Sf(30), Sf(64)), Dirty() ? P->accent : P->dim, false, StringAlignmentNear,
      StringAlignmentCenter);
}

void PaintContent(Graphics* g) {
  DoLayout();
  const RectF cr = ContentRect();
  SolidBrush bg(C(P->bg));
  g->FillRectangle(&bg, cr);
  GraphicsState st = g->Save();
  g->SetClip(cr, CombineModeIntersect);
  const float cw = Content_W();
  const float x0 = cr.X + (cr.Width - cw) / 2;
  for (const Item& it : g_items) {
    const float y = cr.Y + it.y - g_scroll, h = it.h, x = x0 + it.x, w = it.w;
    if (y + h < cr.Y - 4 || y > cr.GetBottom() + 4) continue;
    switch (it.t) {
      case IT::Update: DrawUpdate(g, x, y, w); break;
      case IT::Rec: DrawRec(g, it, x, y, w); break;
      case IT::Warn: DrawWarn(g, x, y, w); break;
      case IT::Title: DrawTitle(g, it, x, y, w); break;
      case IT::Feature: DrawFeature(g, *it.f, x, y, w, h); break;
      case IT::Presets: DrawPresets(g, x, y, w); break;
      case IT::Setup: DrawSetup(g, x, y, w); break;
      case IT::Install: DrawInstall(g, x, y, w); break;
      case IT::Section: DrawSection(g, it, x, y, w); break;
      case IT::Row: DrawRow(g, it.row, x, y, w, h); break;
      case IT::Banner: DrawBanner(g, it, x, y, w); break;
      case IT::AdvHead: DrawAdvHead(g, it, x, y, w); break;
    }
  }
  g->Restore(st);
  // scrollbar: drag the thumb, or click the track to jump there
  if (MaxScroll() > 0) {
    const RectF tr = ScrollTrack(), th = ScrollThumb();
    Hit h;
    h.r = tr;
    h.k = H_SCROLL;
    const int hi = AddHit(h);
    const bool active = Hovered(hi) || (g_drag >= 0 && g_drag_hit.k == H_SCROLL);
    if (active) FillRR(g, RectF(tr.X + Sf(3), tr.Y, tr.Width - Sf(6), tr.Height), Sf(4), P->track, 90);
    const float bw = active ? Sf(8) : Sf(5);
    FillRR(g, RectF(tr.GetRight() - Sf(4) - bw, th.Y, bw, th.Height), bw / 2, active ? P->dim : P->faint, active ? 230 : 150);
  }
}

// ---- the details view: a feature in full size, over a dimmed window ---------------------------
// Feature::details: lines; "- " = a bullet with a hanging indent, "# " = a small heading, "" = a gap.
// g == nullptr measures. Returns the height.
float RichText(Graphics* g, const std::wstring& text, float x, float y, float w) {
  const float y0 = y;
  const float para = Sf(8), bullet_in = Sf(18);
  size_t p = 0;
  bool first = true;
  while (p <= text.size()) {
    size_t e = text.find(L'\n', p);
    if (e == std::wstring::npos) e = text.size();
    std::wstring ln = text.substr(p, e - p);
    p = e + 1;
    if (ln.empty()) {
      y += para;
      if (e == text.size()) break;
      continue;
    }
    if (ln.rfind(L"# ", 0) == 0) {
      const std::wstring t = ln.substr(2);
      if (!first) y += Sf(4);
      const float h = TextH(t, F.semi.get(), w);
      Txt(g, t, F.semi.get(), RectF(x, y, w, h), P->accent);
      y += h + Sf(3);
    } else if (ln.rfind(L"- ", 0) == 0) {
      const std::wstring t = ln.substr(2);
      const float h = TextH(t, F.body.get(), w - bullet_in);
      if (g) {
        SolidBrush dot(C(P->accent));
        const float d = Sf(5);
        g->FillEllipse(&dot, x + Sf(5), y + LineH(F.body.get()) / 2 - d / 2, d, d);
      }
      Txt(g, t, F.body.get(), RectF(x + bullet_in, y, w - bullet_in, h), P->text, true, StringAlignmentNear, StringAlignmentNear, 225);
      y += h + Sf(4);
    } else {
      const float h = TextH(ln, F.body.get(), w);
      Txt(g, ln, F.body.get(), RectF(x, y, w, h), P->text, true, StringAlignmentNear, StringAlignmentNear, 225);
      y += h + Sf(4);
    }
    first = false;
    if (e == text.size()) break;
  }
  return y - y0;
}

// The dimmed window and the panel in its middle; a click outside the panel closes it.
RectF ModalPanel(Graphics* g, float pw, float ph) {
  RECT rc = Client();
  const float W_ = static_cast<float>(rc.right), H_ = static_cast<float>(rc.bottom);
  SolidBrush dim(C(0x000000, 165));
  g->FillRectangle(&dim, 0.f, 0.f, W_, H_);
  Hit h;
  h.r = RectF(0, 0, W_, H_);
  h.k = H_MODAL_CLOSE;
  h.fixed = true;
  AddHit(h);
  const RectF panel((W_ - pw) / 2, (H_ - ph) / 2, pw, ph);
  FillRR(g, RectF(panel.X + 2, panel.Y + 6, panel.Width, panel.Height), Sf(16), 0x000000, 90);
  FillRR(g, panel, Sf(16), P->card);
  StrokeRR(g, panel, Sf(16), P->border);
  h.r = panel;
  h.k = H_SWALLOW;
  AddHit(h);
  return panel;
}

// The round X, top right.
void ModalX(Graphics* g, RectF xr) {
  Hit h;
  h.r = xr;
  h.k = H_MODAL_CLOSE;
  h.fixed = true;
  const int hi = AddHit(h);
  const float cb = xr.Width, c = Sf(6.5f);
  FillRR(g, xr, cb / 2, Hovered(hi) ? P->hover : P->bg);
  Pen pen(C(P->text), Sf(1.8f));
  g->DrawLine(&pen, xr.X + cb / 2 - c, xr.Y + cb / 2 - c, xr.X + cb / 2 + c, xr.Y + cb / 2 + c);
  g->DrawLine(&pen, xr.X + cb / 2 + c, xr.Y + cb / 2 - c, xr.X + cb / 2 - c, xr.Y + cb / 2 + c);
}

// A thin bar and a fade at the cut edges say there is more.
void ModalMore(Graphics* g, RectF panel, RectF view, float body_h) {
  if (g_modal_max <= 0) return;
  const float tk = std::max(Sf(30), view.Height * view.Height / body_h);
  const float tyy = view.Y + (view.Height - tk) * (g_modal_scroll / g_modal_max);
  FillRR(g, RectF(panel.GetRight() - Sf(10), tyy, Sf(5), tk), Sf(2.5f), P->faint, 160);
  const float fh = Sf(18);
  if (g_modal_scroll > 0) {
    LinearGradientBrush lg(RectF(panel.X, view.Y - 1, panel.Width, fh + 2), C(P->card, 255), C(P->card, 0), LinearGradientModeVertical);
    g->FillRectangle(&lg, RectF(panel.X + 1, view.Y, panel.Width - Sf(14), fh));
  }
  if (g_modal_scroll < g_modal_max) {
    LinearGradientBrush lg(RectF(panel.X, view.GetBottom() - fh - 1, panel.Width, fh + 2), C(P->card, 0), C(P->card, 255),
                           LinearGradientModeVertical);
    g->FillRectangle(&lg, RectF(panel.X + 1, view.GetBottom() - fh, panel.Width - Sf(14), fh));
  }
}

// The update's "What's new": every release since this build, newest first. The heights are measured once per width.
void PaintNotes(Graphics* g) {
  const upd::Status u = upd::Get();
  static std::shared_ptr<const std::vector<pstf::ReleaseNotes>> shown;
  static float shown_w = 0, body_h = 0;
  struct Block { std::wstring text; Font* font; DWORD col; float in, h, after; bool dot; };
  static std::vector<Block> blocks;
  RECT rc = Client();
  const float W_ = static_cast<float>(rc.right), H_ = static_cast<float>(rc.bottom);
  const float pw = std::min(Sf(900), W_ - Sf(80)), pad = Sf(28), iw = pw - 2 * pad;
  if (shown != u.notes || shown_w != iw) {
    shown = u.notes;
    shown_w = iw;
    body_h = 0;
    blocks.clear();
  }
  if (blocks.empty() && shown) {
    auto add = [&](const std::string& t, Font* f, DWORD col, float in, float after, bool dot = false) {
      if (t.empty()) return;
      Block b{W(t), f, col, in, 0, after, dot};
      b.h = TextH(b.text, f, iw - in);
      body_h += b.h + after;
      blocks.push_back(std::move(b));
    };
    for (const pstf::ReleaseNotes& r : *shown) {
      if (!blocks.empty()) blocks.back().after += Sf(18), body_h += Sf(18);
      add(r.tag + (r.date.empty() ? "" : "  ·  " + r.date), F.title.get(), 0, 0, Sf(8));
      for (const pstf::NoteLine& l : r.lines) {
        if (l.kind == pstf::NoteLine::Heading) add(l.text, F.semi.get(), 1, 0, Sf(5));
        else if (l.kind == pstf::NoteLine::Para) add(l.text, F.body.get(), 2, 0, Sf(10));
        else {
          add(l.title, F.semi.get(), 0, Sf(18), l.text.empty() ? Sf(10) : Sf(2), true);
          add(l.text, F.body.get(), 2, Sf(18), Sf(10), l.title.empty());
        }
      }
    }
  }
  const std::wstring title = Twf(T::win_upd_since, {upd::Version()});
  const float th = std::max(TextH(title, F.page.get(), iw - Sf(60)), Sf(34)), head_h = th + Sf(14), foot_h = Sf(34) + Sf(14);
  const RectF panel = ModalPanel(g, pw, std::min(pad + head_h + body_h + foot_h + pad, H_ - Sf(40)));
  const float x = panel.X + pad;
  float y = panel.Y + pad;
  Txt(g, title, F.page.get(), RectF(x, y, iw - Sf(60), th), P->text);
  ModalX(g, RectF(panel.GetRight() - pad - Sf(34) + Sf(8), y - Sf(2), Sf(34), Sf(34)));
  y += head_h;
  const RectF view(panel.X, y, panel.Width, panel.GetBottom() - pad - foot_h - y);
  g_modal_max = std::max(0.f, body_h - view.Height);
  g_modal_scroll = std::clamp(g_modal_scroll, 0.f, g_modal_max);
  GraphicsState st = g->Save();
  g->SetClip(view, CombineModeIntersect);
  y -= g_modal_scroll;
  for (const Block& b : blocks) {
    if (y + b.h > view.Y && y < view.GetBottom()) {
      if (b.dot) {
        SolidBrush dot(C(P->accent));
        const float d = Sf(5);
        g->FillEllipse(&dot, x + Sf(5), y + LineH(b.font) / 2 - d / 2, d, d);
      }
      Txt(g, b.text, b.font, RectF(x + b.in, y, iw - b.in, b.h), b.col == 1 ? P->accent : b.col == 2 ? P->dim : P->text);
    }
    y += b.h + b.after;
  }
  g->Restore(st);
  ModalMore(g, panel, view, body_h);
  const float by = panel.GetBottom() - pad - Sf(34) + Sf(4);
  auto button = [&](RectF r, const std::wstring& t, HitKind k, int style) {
    Hit h;
    h.r = r;
    h.k = k;
    h.s = u.rel.page;
    h.fixed = true;
    const int hi = AddHit(h);
    Button(g, r, t, style, Hovered(hi));
  };
  if (u.rel.page.rfind("https://github.com/", 0) == 0) {
    const std::wstring gh = Tw(T::win_upd_github);
    button(RectF(x, by, TextW(gh, F.semi.get()) + Sf(28), Sf(34)), gh, H_LINK, 0);
  }
  float bx = panel.GetRight() - pad;
  if (u.state == upd::State::Available || u.state == upd::State::Ready) {
    const std::wstring go = Tw(u.state == upd::State::Ready ? T::win_upd_install : T::win_upd_now);
    const float bw = std::max(Sf(110), TextW(go, F.semi.get()) + Sf(28));
    button(RectF(bx - bw, by, bw, Sf(34)), go, H_UPD_GO, 1);
    bx -= bw + Sf(10);
  }
  button(RectF(bx - Sf(110), by, Sf(110), Sf(34)), Tw(T::win_close), H_MODAL_CLOSE, 0);
}

void PaintModal(Graphics* g) {
  if (!g_modal) return;
  const Feature& f = *g_modal;
  RECT rc = Client();
  const float W_ = static_cast<float>(rc.right), H_ = static_cast<float>(rc.bottom);
  const std::string id = f.id;
  const bool is_wasd = id == "action:wasd";
  const int ri = RowOf(id);
  Row* row = ri >= 0 ? &g_rows[ri] : nullptr;
  const bool is_switch = is_wasd || (row && row->kind == pstf::IniKind::Bool);
  const bool enabled =
      (is_wasd ? g_lua_found : (row ? row->available : true)) && BlockedRow(id).id.empty();
  const bool on = is_wasd ? g_wasd_want : (row && row->value == "1");
  Media* m = MediaFor(f, true);

  const float pw = std::min(Sf(1180), W_ - Sf(80)), pad = Sf(28);
  const float iw = pw - 2 * pad;
  // media: as large as the window allows, 16:9
  float mw = 0, mh = 0;
  if (m) {
    mh = std::min(iw * 9 / 16, (H_ - Sf(220)) * 0.58f);
    mh = std::max(mh, Sf(180));
    mw = mh * 16 / 9;
  }
  const std::wstring title = W(f.title), blurb = W(f.blurb);
  const std::wstring details = *f.details ? W(f.details) : (row ? W(row->help) : L"");
  const float th = TextH(title, F.page.get(), iw - Sf(120));
  const float bh = TextH(blurb, F.title.get(), iw);
  const float dh = details.empty() ? 0 : RichText(nullptr, details, 0, 0, iw);
  float sub_h = 0;
  for (const SubKey& sk : f.subs) sub_h += SubSwitch(nullptr, sk, 0, 0, iw);
  std::wstring note;
  if (f.need != Need::None && !NeedMet(f.need)) note = NeedText(f.need);
  const float nh = note.empty() ? 0 : TextH(note, F.body.get(), iw - Sf(24)) + Sf(44);
  const float head_h = std::max(th, Sf(34)) + Sf(10) + Sf(34);  // title row + badge row
  const float body_h = (m ? mh + Sf(18) : 0) + bh + Sf(14) + (sub_h ? sub_h + Sf(12) : 0) + (dh ? Sf(26) + dh + Sf(10) : 0) +
                       (nh ? nh + Sf(8) : 0);
  const float foot_h = Sf(34) + Sf(14);
  const RectF panel = ModalPanel(g, pw, std::min(pad + head_h + body_h + foot_h + pad, H_ - Sf(40)));
  const float x = panel.X + pad;
  float y = panel.Y + pad;
  Txt(g, title, F.page.get(), RectF(x, y, iw - Sf(120), th), P->text);
  // switch and close button, top right
  const float cb = Sf(34);
  RectF xr(panel.GetRight() - pad - cb + Sf(8), y - Sf(2), cb, cb);
  ModalX(g, xr);
  if (is_switch) {
    RectF sr(xr.X - Sf(18) - Sf(46), y + Sf(1), Sf(46), Sf(26));
    Hit h;
    h.r = sr;
    h.k = is_wasd ? H_WASD : H_TOGGLE;
    h.a = ri;
    h.enabled = enabled;
    h.fixed = true;
    const int hi = AddHit(h);
    Switch(g, sr, on, enabled, Hovered(hi));
  }
  y += std::max(th, Sf(34)) + Sf(10);
  if (is_wasd || row) FeatureBadge(g, f, row, x, y);
  y += Sf(34);

  // the body scrolls when it does not fit
  const RectF view(panel.X, y, panel.Width, panel.GetBottom() - pad - foot_h - y);
  g_modal_max = std::max(0.f, body_h - view.Height);
  g_modal_scroll = std::clamp(g_modal_scroll, 0.f, g_modal_max);
  GraphicsState st = g->Save();
  g->SetClip(view, CombineModeIntersect);
  y -= g_modal_scroll;
  auto visible = [&](float top, float h) { return top + h > view.Y && top < view.GetBottom(); };
  if (m) {
    if (visible(y, mh)) PaintMedia(g, *m, f.media, RectF(x + (iw - mw) / 2, y, mw, mh));
    y += mh + Sf(18);
  }
  Txt(g, blurb, F.title.get(), RectF(x, y, iw, bh), P->text);
  y += bh + Sf(14);
  if (sub_h) {
    for (const SubKey& sk : f.subs) {
      const bool vis = visible(y, Sf(28));
      const bool rec = g_record;
      g_record = rec && vis;  // a hidden switch takes no clicks
      y += SubSwitch(g, sk, x, y, iw, true);
      g_record = rec;
    }
    y += Sf(12);
  }
  if (dh) {
    Txt(g, Tw(T::win_details), F.semi.get(), RectF(x, y, iw, Sf(22)), P->dim, false);
    y += Sf(26);
    RichText(g, details, x, y, iw);
    y += dh + Sf(10);
  }
  if (nh) {
    FillRR(g, RectF(x, y, iw, nh), Sf(10), P->warn_bg);
    StrokeRR(g, RectF(x, y, iw, nh), Sf(10), P->warn, 1, 130);
    Txt(g, note, F.body.get(), RectF(x + Sf(12), y + Sf(8), iw - Sf(24), nh - Sf(40)), P->warn);
    const std::wstring lk = NeedLink(f.need);
    RectF br(x + Sf(12), y + nh - Sf(34), TextW(lk, F.semi.get()) + Sf(28), Sf(28));
    if (visible(br.Y, br.Height)) {
      Hit h;
      h.r = br;
      h.k = H_LINK;
      h.s = NeedUrl(f.need);
      h.fixed = true;
      const int hi = AddHit(h);
      Button(g, br, lk, 0, Hovered(hi));
    }
    y += nh + Sf(8);
  }
  g->Restore(st);
  ModalMore(g, panel, view, body_h);
  // sound samples and a Close button along the bottom
  float bx = x;
  const float by = panel.GetBottom() - pad - Sf(34) + Sf(4);
  for (const std::string& smp : SplitSamples(f.sample)) {
    const std::wstring lb = SampleLabel(smp);
    const float bw = TextW(lb, F.semi.get()) + Sf(28);
    RectF br(bx, by, bw, Sf(34));
    Hit h;
    h.r = br;
    h.k = H_SAMPLE;
    h.s = smp;
    h.fixed = true;
    const int hi = AddHit(h);
    Button(g, br, lb, 0, Hovered(hi));
    bx += bw + Sf(8);
  }
  RectF cl(panel.GetRight() - pad - Sf(110), by, Sf(110), Sf(34));
  Hit h;
  h.r = cl;
  h.k = H_MODAL_CLOSE;
  h.fixed = true;
  const int hi = AddHit(h);
  Button(g, cl, Tw(T::win_close), 1, Hovered(hi));
}

HDC g_mem = nullptr;
HBITMAP g_membmp = nullptr;
SIZE g_memsz{0, 0};

struct PaintStats {
  double ms = 0, max_ms = 0;
  long long n = 0, full = 0;
  double px = 0;  // painted area, pixels
} g_pstat;

// ---- the start choice (--start-choice) -------------------------------------------------------------
// The game's first start with the mod (core/start_choice.h): two cards (Vanilla with enhanced graphics, Recommended),
// the bigger party, and Start the game or I'll configure it myself (this window with the pick in it; the game waits for it).
pstf::StartPick StartPickNow() { return g_start_pick == 0 ? pstf::StartPick::Graphics : pstf::StartPick::Recommended; }

float StartButtonW(const std::wstring& t) { return std::max(Sf(150), TextW(t, F.semi.get()) + Sf(40)); }

void PaintStart(Graphics* g) {
  const RECT rc = Client();
  const float ww = static_cast<float>(rc.right), wh = static_cast<float>(rc.bottom);
  const float pad = Sf(32), gap = Sf(20), ip = Sf(16);
  float y = pad;
  // the welcome
  const float logo = Sf(44), tx = pad + logo + Sf(14), tw = ww - tx - pad;
  const std::wstring title = Tw(T::start_title), intro = Tw(T::start_intro);
  const float th = TextH(title, F.page.get(), tw), ih = TextH(intro, F.body.get(), tw);
  if (g_logo) g->DrawImage(g_logo, pad, y, logo, logo);
  Txt(g, title, F.page.get(), RectF(tx, y - Sf(3), tw, th), P->text);
  Txt(g, intro, F.body.get(), RectF(tx, y + th + Sf(1), tw, ih), P->dim);
  y += std::max(logo, th + Sf(1) + ih) + Sf(22);
  // from the bottom up: the buttons, notes on what is not installed (beside the buttons, or above them when they do not fit
  // there: longer languages), the party
  const float bh = Sf(40), by = wh - pad - bh, party_h = Sf(64), lh = Sf(20);
  const std::wstring go = Tw(T::start_go), tune = Tw(T::start_tune);
  const RectF gr(ww - pad - StartButtonW(go), by, StartButtonW(go), bh);
  const RectF tr(gr.X - Sf(12) - StartButtonW(tune), by, StartButtonW(tune), bh);
  struct Note { T text, link; const char* url; };
  std::vector<Note> notes;
  if (g_inst.hd_areas == 0 || g_inst.baked == 0) notes.push_back({T::start_downloads, T::start_get_downloads, kUrlHd});
  if (g_inst.voice_files == 0) notes.push_back({T::start_voices, T::start_get_voices, kUrlVoice});
  auto note_w = [&](const Note& n) {
    return TextW(Tw(n.text), F.sm.get()) + Sf(8) + TextW(Tw(n.link), F.semi.get()) + Sf(4);
  };
  bool beside = static_cast<float>(notes.size()) * lh <= bh;
  for (const Note& n : notes) beside = beside && note_w(n) <= tr.X - Sf(16) - pad;
  const float notes_h = beside || notes.empty() ? 0.f : static_cast<float>(notes.size()) * lh + Sf(10);
  const float py = by - Sf(18) - notes_h - party_h;
  // the two cards
  const float cw = (ww - 2 * pad - gap) / 2;
  float ch = 0;  // as tall as the taller card wants (a 16:9 picture, the name, the text), squeezed to the room there is
  for (int card = 0; card < 2; ++card) {
    const std::wstring b = Tw(card == 0 ? T::start_graphics_text : T::start_recommended_text);
    const float iw = cw - 2 * ip;
    ch = std::max(ch, ip + iw * 9.f / 16.f + Sf(12) + LineH(F.title.get()) + Sf(6) + TextH(b, F.sm.get(), iw) + ip);
  }
  ch = std::max(Sf(160), std::min(ch, py - Sf(16) - y));
  for (int card = 0; card < 2; ++card) {
    const RectF cr(pad + card * (cw + gap), y, cw, ch);
    const bool sel = g_start_pick == card;
    Hit h;
    h.r = cr;
    h.k = H_START_PICK;
    h.a = card;
    h.fixed = true;
    const int hi = AddHit(h);
    FillRR(g, cr, Sf(12), Hovered(hi) && !sel ? P->hover : P->card);
    StrokeRR(g, cr, Sf(12), sel ? P->accent : P->border, sel ? 2.f : 1.f);
    const pstf::Preset preset = card == 0 ? pstf::Preset::VanillaGraphics : pstf::Preset::Recommended;
    const std::wstring name = W(pstf::PresetTitle(preset)), blurb = Tw(card == 0 ? T::start_graphics_text : T::start_recommended_text);
    const float iw = cw - 2 * ip, title_h = LineH(F.title.get()), blurb_h = TextH(blurb, F.sm.get(), iw);
    const float media_room = ch - ip - Sf(12) - title_h - Sf(6) - blurb_h - ip;
    float mh = std::min(media_room, iw * 9.f / 16.f), mw = mh * 16.f / 9.f;
    float ty = cr.Y + ip;
    if (const pstf::Feature* f = pstf::FindFeature(card == 0 ? "lighting.enabled" : "tbc.enabled"); f && mh > Sf(60)) {
      if (Media* m = MediaFor(*f)) {
        const RectF mr(cr.X + (cw - mw) / 2, ty, mw, mh);
        const size_t before = g_hits.size();
        PaintMedia(g, *m, f->media, mr);
        if (g_record && g_hits.size() > before) g_hits.resize(before);  // the card takes the click, not the before/after
        ty += mh + Sf(12);
      }
    }
    // the radio mark, the name, the badge
    const float rd = Sf(18);
    const RectF rr(cr.X + ip, ty + (title_h - rd) / 2, rd, rd);
    Pen ring(C(sel ? P->accent : P->faint), Sf(1.6f));
    g->DrawEllipse(&ring, rr.X, rr.Y, rr.Width, rr.Height);
    if (sel) {
      SolidBrush dot(C(P->accent));
      g->FillEllipse(&dot, rr.X + Sf(4.5f), rr.Y + Sf(4.5f), rd - Sf(9), rd - Sf(9));
    }
    const float nx = rr.GetRight() + Sf(10);
    Txt(g, name, F.title.get(), RectF(nx, ty, iw - (nx - cr.X - ip), title_h), P->text, false);
    ty += title_h + Sf(6);
    Txt(g, blurb, F.sm.get(), RectF(cr.X + ip, ty, iw, blurb_h), P->dim);
  }
  // the bigger party, with either card
  {
    const RectF pr(pad, py, ww - 2 * pad, party_h);
    Hit h;
    h.r = pr;
    h.k = H_START_PARTY;
    h.fixed = true;
    const int hi = AddHit(h);
    FillRR(g, pr, Sf(12), Hovered(hi) ? P->hover : P->card);
    StrokeRR(g, pr, Sf(12), P->border);
    const RectF sr(pr.GetRight() - ip - Sf(46), pr.Y + (party_h - Sf(26)) / 2, Sf(46), Sf(26));
    const float lw = sr.X - Sf(16) - (pr.X + ip);
    Txt(g, Tw(T::start_party), F.semi.get(), RectF(pr.X + ip, pr.Y + Sf(12), lw, Sf(20)), P->text, false);
    Txt(g, Tw(T::start_party_text), F.sm.get(), RectF(pr.X + ip, pr.Y + Sf(34), lw, Sf(20)), P->dim, false);
    Switch(g, sr, g_start_party, true, Hovered(hi));
  }
  // the buttons
  Hit hg;
  hg.r = gr;
  hg.k = H_START_GO;
  hg.fixed = true;
  const int hgi = AddHit(hg);
  Button(g, gr, go, 1, Hovered(hgi));
  Hit ht;
  ht.r = tr;
  ht.k = H_START_TUNE;
  ht.fixed = true;
  const int hti = AddHit(ht);
  Button(g, tr, tune, 0, Hovered(hti));
  // the notes: the HD art and lighting, the voices; a line that fits nowhere wraps its text
  float ny = beside ? by + (bh - lh * static_cast<float>(notes.size())) / 2 : py + party_h + Sf(10);
  const float room = beside ? tr.X - Sf(16) - pad : ww - 2 * pad;
  for (const Note& n : notes) {
    const std::wstring text = Tw(n.text), link = Tw(n.link);
    const float lw = TextW(link, F.semi.get()) + Sf(4), nw = std::min(TextW(text, F.sm.get()) + Sf(2), room - Sf(8) - lw);
    Txt(g, text, F.sm.get(), RectF(pad, ny, nw, lh), P->dim, false, StringAlignmentNear, StringAlignmentCenter);
    const RectF lr(pad + nw + Sf(6), ny, lw, lh);
    Hit hl;
    hl.r = lr;
    hl.k = H_LINK;
    hl.s = n.url;
    hl.fixed = true;
    const int hli = AddHit(hl);
    Txt(g, link, F.semi.get(), lr, Hovered(hli) ? P->text : P->accent, false, StringAlignmentNear, StringAlignmentCenter);
    ny += lh;
  }
}

double NowMs() {
  LARGE_INTEGER f, c;
  QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&c);
  return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(f.QuadPart);
}

void OnPaint() {
  const double t0 = NowMs();
  PAINTSTRUCT ps;
  HDC hdc = BeginPaint(g_wnd, &ps);
  RECT rc = Client();
  if (!g_mem || g_memsz.cx != rc.right || g_memsz.cy != rc.bottom) {
    if (g_membmp) DeleteObject(g_membmp);
    if (!g_mem) g_mem = CreateCompatibleDC(hdc);
    g_membmp = CreateCompatibleBitmap(hdc, std::max<LONG>(1, rc.right), std::max<LONG>(1, rc.bottom));
    SelectObject(g_mem, g_membmp);
    g_memsz = {rc.right, rc.bottom};
  }
  const bool full = ps.rcPaint.left <= 0 && ps.rcPaint.top <= 0 && ps.rcPaint.right >= rc.right && ps.rcPaint.bottom >= rc.bottom;
  g_record = full;
  if (full) g_hits.clear();
  ++g_paint_no;
  {
    Graphics g(g_mem);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetClip(Rect(ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left, ps.rcPaint.bottom - ps.rcPaint.top));
    SolidBrush bg(C(P->bg));
    g.FillRectangle(&bg, 0, 0, rc.right, rc.bottom);
    if (g_start_choice) {
      PaintStart(&g);
    } else {
      PaintContent(&g);
      PaintNav(&g);
      PaintHeader(&g);
      PaintFooter(&g);
    }
    if (!g_start_choice && ModalOpen()) {
      if (g_record) g_hits.clear();  // only the details view takes the mouse while it is open
      if (g_notes_open) PaintNotes(&g);
      else PaintModal(&g);
    }
  }
  BitBlt(hdc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left, ps.rcPaint.bottom - ps.rcPaint.top, g_mem,
         ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
  EndPaint(g_wnd, &ps);
  g_record = true;
  const double d = NowMs() - t0;
  g_pstat.ms += d;
  g_pstat.max_ms = std::max(g_pstat.max_ms, d);
  ++g_pstat.n;
  if (full) ++g_pstat.full;
  g_pstat.px += static_cast<double>(ps.rcPaint.right - ps.rcPaint.left) * (ps.rcPaint.bottom - ps.rcPaint.top);
}

// --bench: the window runs as for a person; after a second to settle, measure g_bench_ms.
int RunBench() {
  auto pump = [](double ms) {
    for (const double t0 = NowMs(); NowMs() - t0 < ms;) {
      MSG m;  // a busy window always has a paint pending: watch the clock inside this loop too
      while (NowMs() - t0 < ms && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
      }
      MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
    }
  };
  pump(1000);
  g_pstat = {};
  media::GetStats() = {};
  const double t0 = NowMs();
  pump(g_bench_ms);
  const double secs = (NowMs() - t0) / 1000.0;
  int playing = 0, vw = 0, vh = 0;
  for (auto& [k, m] : g_media)
    if (m.video && m.seen + 1 >= g_paint_no) {
      ++playing;
      vw = m.video->Width();
      vh = m.video->Height();
    }
  RECT rc = Client();
  const media::Stats& v = media::GetStats();
  char buf[1024];
  snprintf(buf, sizeof(buf),
           "client %ldx%ld, %.1f s, videos playing %d (last %dx%d)\n"
           "video: %.1f frames/s shown (%.1f per video, clips are 30), %lld skipped, latest frame up to %.0f ms late\n"
           "decode+copy: %.1f ms/s of the UI thread, worst tick %.1f ms\n"
           "paint: %.1f paints/s (%lld full), %.2f ms each, worst %.1f ms, %.0f ms/s, %.2f Mpx/s\n"
           "ui thread busy: %.0f %%\n",
           rc.right, rc.bottom, secs, playing, vw, vh, v.frames / secs, playing ? v.frames / secs / playing : 0.0, v.skipped,
           v.lag_max_ms, v.tick_ms / secs, v.tick_max_ms, g_pstat.n / secs, g_pstat.full,
           g_pstat.n ? g_pstat.ms / g_pstat.n : 0.0, g_pstat.max_ms, g_pstat.ms / secs, g_pstat.px / secs / 1e6,
           (v.tick_ms + g_pstat.ms) / secs / 10.0);
  std::ofstream f(pstf::plat::Local(g_bench), std::ios::binary);
  f << buf;
  return f ? 0 : 4;
}

// ---- theme -----------------------------------------------------------------------------------
bool SystemLight() {
  DWORD v = 1, sz = sizeof(v);
  RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
               RRF_RT_REG_DWORD, nullptr, &v, &sz);
  return v != 0;
}

void ApplyTheme() {
  const bool light = g_theme_pref == "light" || (g_theme_pref == "auto" && SystemLight());
  P = light ? &kLight : &kDark;
  const BOOL dark = !light;
  DwmSetWindowAttribute(g_wnd, 20, &dark, sizeof(dark));  // DWMWA_USE_IMMERSIVE_DARK_MODE
  DwmSetWindowAttribute(g_wnd, 19, &dark, sizeof(dark));
  if (g_search) InvalidateRect(g_search, nullptr, TRUE);
  Redraw();
}

void MakeFonts() {
  F.fam = std::make_unique<FontFamily>(L"Segoe UI");
  auto mk = [&](float px, int style) { return std::make_unique<Font>(F.fam.get(), Sf(px), style, UnitPixel); };
  F.page = mk(28, FontStyleBold);
  F.title = mk(17, FontStyleBold);
  F.body = mk(14, FontStyleRegular);
  F.sm = mk(13, FontStyleRegular);
  F.semi = mk(13, FontStyleBold);
  F.tiny = mk(11.5f, FontStyleBold);
  FontFamily sym(L"Segoe UI Symbol");
  F.glyph = std::make_unique<Font>(&sym, Sf(16), FontStyleRegular, UnitPixel);
}

// ---- actions ---------------------------------------------------------------------------------
void CancelEdit() {
  if (g_edit) {
    HWND e = g_edit;
    g_edit = nullptr;
    DestroyWindow(e);
  }
}

void SetRow(int ri, const std::string& v) {
  if (ri < 0 || !g_rows[ri].available) return;
  g_rows[ri].value = v;
  g_status.clear();
  UpdateTitle();
  g_layout_dirty = true;  // notes and badges may change the height
  Redraw();
}

void Toggle(int ri) {
  if (ri < 0) return;
  SetRow(ri, g_rows[ri].value == "1" ? "0" : "1");
}

bool GuardGame(const wchar_t* what) {
  if (!GameRunning()) return true;
  MessageBoxW(g_wnd,
              Twf(T::win_guard_game, {N(what)}).c_str(), Tw(T::win_title).c_str(), MB_ICONWARNING);
  return false;
}

bool ValidateAll() {
  for (const Row& r : g_rows) {
    if (pstf::IniValueValid(r.kind, r.value)) continue;
    const std::wstring msg = Twf(r.kind == pstf::IniKind::Int ? T::win_not_number : T::win_not_valid, {r.key, r.value});
    MessageBoxW(g_wnd, msg.c_str(), Tw(T::win_title).c_str(), MB_ICONWARNING);
    return false;
  }
  return true;
}

bool DoSave() {
  CancelEdit();
  if (!ValidateAll()) return false;
  bool lua_changed = g_lua_found && g_wasd_want != WasdApplied();
  for (const Row& r : g_rows) lua_changed |= !r.lua_section.empty() && r.value != r.saved;
  if (lua_changed && !GuardGame(Tw(T::win_settings_change).c_str())) return false;
  std::wstring err;
  if (!SaveModel(&err)) {
    MessageBoxW(g_wnd, err.c_str(), Tw(T::win_title).c_str(), MB_ICONERROR);
    return false;
  }
  if (g_first_run) {
    UiSet("setup_done", "1");
    g_first_run = false;
  }
  g_status = Tw(T::win_saved);
  UpdateTitle();
  g_layout_dirty = true;
  Redraw();
  return true;
}

bool ConfirmClose() {
  if (!Dirty()) return true;
  const int a = MessageBoxW(g_wnd, Tw(T::win_ask_save).c_str(), Tw(T::win_title).c_str(), MB_YESNOCANCEL | MB_ICONQUESTION);
  if (a == IDCANCEL) return false;
  return a == IDNO || DoSave();
}

// A preset's values into the window's rows (saved with Save, like any change).
void ApplyPreset(int i) {
  const std::vector<pstf::Preset>& ps = pstf::Presets();
  if (i < 0 || i >= static_cast<int>(ps.size())) return;
  int n = 0;
  for (const auto& [id, v] : pstf::PresetChanges(ps[i], g_entries, RowValue)) {
    const int ri = RowOf(id);
    if (ri < 0 || !g_rows[ri].available) continue;
    g_rows[ri].value = v;
    ++n;
  }
  if (const int ri = RowOf(pstf::kStartChoiceId); ri >= 0) g_rows[ri].value = "0";  // a preset picked here answers the start choice
  g_status = Twf(T::preset_picked, {pstf::PresetTitle(ps[i]), std::to_string(n)});
  UpdateTitle();
  g_layout_dirty = true;  // notes and badges may change the height
  Redraw();
}

void LayoutChildren();

// The start choice answered: the pick's values saved (and the question with them). tune = I'll configure it myself: this window
// becomes the full options window with the pick in it, and the game starts when it closes.
void FinishStart(bool tune) {
  for (const auto& [id, v] : pstf::StartChoiceValues(StartPickNow(), g_start_party, g_entries)) {
    const int ri = RowOf(id);
    if (ri >= 0 && g_rows[ri].available) g_rows[ri].value = v;
  }
  std::wstring err;
  if (!SaveModel(&err)) MessageBoxW(g_wnd, err.c_str(), Tw(T::start_title).c_str(), MB_ICONERROR);
  if (!tune) {
#ifdef _WIN32
    AllowSetForegroundWindow(ASFW_ANY);  // the game's window comes up next: let it take the front
#endif
    DestroyWindow(g_wnd);
    return;
  }
  g_start_choice = false;
  g_cat = 0;
  g_status = Tw(T::win_saved);  // the pick is on disk already: what is changed here now is saved with Save
#ifdef _WIN32  // the full window's own size, round the same middle (the Linux stand-in moves only child windows: it stays)
  RECT wr;
  GetWindowRect(g_wnd, &wr);
  const int w = S(1180), h = S(760);
  SetWindowPos(g_wnd, nullptr, std::max<int>(0, (wr.left + wr.right - w) / 2), std::max<int>(0, (wr.top + wr.bottom - h) / 2), w, h,
               SWP_NOZORDER);
#endif
  ShowWindow(g_search, SW_SHOW);
  LayoutChildren();
  UpdateTitle();
  Relayout();
}

// Closed without a pick: the settings stay as they are (a fresh install's are Recommended), the question is answered.
void CloseStart() {
  const int ri = RowOf(pstf::kStartChoiceId);
  if (ri >= 0) g_rows[ri].value = "0";
  std::wstring err;
  SaveModel(&err);
}

void ApplyRecommended() {
  g_wasd_want = true;
  for (const char* id : {"lua:Game Options/Always Run", "lua:Program Options/Disable Cosmetic Attacks",
                         "lua:Game Options/Disable Foot Steps During Combat"}) {
    const int ri = RowOf(id);
    if (ri >= 0) g_rows[ri].value = g_rows[ri].def;
  }
  g_status.clear();
  UpdateTitle();
  Redraw();
}

void PageReset() {
  if (!g_search_text.empty() || g_cat == 0) return;
  const std::string cat = pstf::Categories()[g_cat].id;
  if (MessageBoxW(g_wnd, Tw(T::win_ask_reset).c_str(), Tw(T::win_title).c_str(),
                  MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
    return;
  auto reset = [&](const std::string& id) {
    const int ri = RowOf(id);
    if (ri >= 0 && g_rows[ri].available) g_rows[ri].value = g_rows[ri].def;
  };
  for (int ri : AdvRows(cat))
    if (g_rows[ri].available) g_rows[ri].value = g_rows[ri].def;
  for (const Feature* f : pstf::FeaturesOf(cat)) {
    if (std::string(f->id) == "action:wasd") g_wasd_want = true;
    else reset(f->id);
    for (const TuneKey& t : f->tune) reset(t.id);
    for (const SubKey& sk : f->subs) reset(sk.id);
  }
  g_status.clear();
  UpdateTitle();
  g_layout_dirty = true;
  Redraw();
}

void PlaySample(const std::string& file) {
  const std::wstring p = g_game + L"\\pst_forever\\sounds\\" + W(file);
  if (!Exists(p)) {
    g_status = Twf(T::win_no_sound, {file});
    Redraw();
    return;
  }
  PlaySoundW(p.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
}

void SetCat(int i) {
  CancelEdit();
  g_cat = i;
  g_scroll = g_target = 0;
  if (!g_search_text.empty()) {
    SetWindowTextW(g_search, L"");
    g_search_text.clear();
  }
  Relayout();
}

void CommitEdit(int ri, double lo, double hi) {
  if (!g_edit) return;
  wchar_t buf[256];
  GetWindowTextW(g_edit, buf, 256);
  CancelEdit();
  std::string v = U8(buf);
  const Row& r = g_rows[ri];
  if (r.kind == pstf::IniKind::Int && pstf::IniValueValid(r.kind, v)) {
    if (hi < 1e8) {
      long n = strtol(v.c_str(), nullptr, 0);
      n = std::clamp<long>(n, static_cast<long>(lo), static_cast<long>(hi));
      v = std::to_string(n);
    }
    SetRow(ri, v);
  } else if (r.kind == pstf::IniKind::Text && v.find(';') == std::string::npos) {
    SetRow(ri, v);
  }
}

int g_edit_row = -1;
double g_edit_lo = 0, g_edit_hi = 0;

LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
  if (m == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE)) {
    if (w == VK_RETURN) CommitEdit(g_edit_row, g_edit_lo, g_edit_hi);
    else CancelEdit();
    return 0;
  }
  if (m == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE)) return 0;
  if (m == WM_KILLFOCUS) PostMessageW(GetParent(h), WM_APP + 1, 0, 0);
  return DefSubclassProc(h, m, w, l);
}

void StartEdit(const Hit& h) {
  CancelEdit();
  g_edit_row = h.a;
  g_edit_lo = h.lo;
  g_edit_hi = h.hi;
  const RectF r = h.r;
  g_edit = CreateWindowExW(0, L"EDIT", W(g_rows[h.a].value).c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_CENTER,
                           static_cast<int>(r.X) + S(4), static_cast<int>(r.Y) + S(5), static_cast<int>(r.Width) - S(8),
                           static_cast<int>(r.Height) - S(10), g_wnd, nullptr, GetModuleHandleW(nullptr), nullptr);
  SendMessageW(g_edit, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
  SetWindowSubclass(g_edit, EditProc, 1, 0);
  SetFocus(g_edit);
  SendMessageW(g_edit, EM_SETSEL, 0, -1);
}

void SetSlider(const Hit& h, float mx) {
  int a = 0, b = 0;
  sscanf_s(h.s.c_str(), "%d,%d", &a, &b);
  const double frac = std::clamp((mx - a) / std::max(1.0, static_cast<double>(b - a)), 0.0, 1.0);
  double v = h.lo + (h.hi - h.lo) * frac;
  v = h.lo + std::round((v - h.lo) / h.step) * h.step;
  v = std::clamp(v, h.lo, h.hi);
  const std::string s = std::to_string(static_cast<long>(v));
  if (g_rows[h.a].value != s) SetRow(h.a, s);
}

int HitAt(float x, float y) {
  const RectF cr = ContentRect();
  for (int i = static_cast<int>(g_hits.size()) - 1; i >= 0; --i) {
    const Hit& h = g_hits[i];
    if (!h.r.Contains(x, y)) continue;
    if (!h.fixed && !cr.Contains(x, y)) continue;
    return i;
  }
  return -1;
}

// The worker thread moved on (or the user clicked Install): show it, and install when the download is ready.
void OnUpdateMsg() {
  upd::Status u = upd::Get();
  if (u.state == upd::State::Available && GetEnvironmentVariableW(L"PSTF_UPDATE_AUTO", nullptr, 0)) {  // probe: "Update now"
    g_upd_install = true;
    upd::Download(g_wnd);
    u = upd::Get();
  }
  if (u.manual && u.state == upd::State::UpToDate) g_status = Twf(T::win_latest, {upd::Version()});
  if (u.state == upd::State::Available || u.state == upd::State::Failed) g_status.clear();
  if (u.state == upd::State::Ready && g_upd_install) {
    if (upd::GameRunning()) {
      Relayout();  // the band asks to close the game
      return;
    }
    if (!ConfirmClose()) {  // unsaved changes: saved or dropped first, the window restarts after the update
      Relayout();
      return;
    }
    g_upd_install = false;
    std::wstring err;
    if (upd::Install(g_game, &err)) {
      wchar_t self[MAX_PATH] = {};
      GetModuleFileNameW(nullptr, self, MAX_PATH);
      const std::wstring exe = g_game + L"\\" + kToolExe;
      std::wstring cmd = L"\"" + exe + L"\" --game \"" + g_game + L"\"";
      STARTUPINFOW si{sizeof(si)};
      PROCESS_INFORMATION pi{};
      if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
      }
      DestroyWindow(g_wnd);  // the new window takes over (changes were saved or dropped above)
      return;
    }
    MessageBoxW(g_wnd, err.c_str(), Tw(T::win_update_title).c_str(), MB_ICONWARNING);
  }
  Relayout();
}

void SetCmpFromMouse(const Hit& h, float mx) {
  g_cmp[h.s] = std::clamp((mx - h.r.X) / h.r.Width, 0.f, 1.f);
  g_cmp_user.insert(h.s);
}

void OnClick(int hi, float) {
  if (hi < 0) return;
  const Hit h = g_hits[hi];
  if (!h.enabled && h.k != H_LINK) return;
  switch (h.k) {
    case H_TOGGLE: Toggle(h.a); break;
    case H_WASD:
      if (g_lua_found) {
        g_wasd_want = !g_wasd_want;
        UpdateTitle();
        Redraw();
      }
      break;
    case H_VALUE: StartEdit(h); break;
    case H_RESET: SetRow(h.a, g_rows[h.a].def); break;
    case H_SAMPLE: PlaySample(h.s); break;
    case H_DETAILS:
      SetModal(pstf::FindFeature(h.s));
      Redraw();
      break;
    case H_MODAL_CLOSE:
      SetModal(nullptr);
      Redraw();
      break;
    case H_SWALLOW: break;
    case H_UPD_CHECK:
      upd::Check(g_wnd, true);
      g_status = Tw(T::win_checking_version);
      Redraw();
      break;
    case H_UPD_NOTES: {
      const upd::Status us = upd::Get();
      if (us.notes && !us.notes->empty()) {
        SetModal(nullptr, true);
        Redraw();
        break;
      }
      const std::wstring page = W(us.rel.page);  // notes we could not read: the release page
      if (page.rfind(L"https://github.com/", 0) == 0) ShellExecuteW(g_wnd, L"open", page.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      break;
    }
    case H_UPD_LATER:
      g_upd_install = false;
      upd::Dismiss();
      Relayout();
      break;
    case H_UPD_GO:
      if (g_notes_open) SetModal(nullptr);  // the band shows how the download goes
      g_upd_install = true;
      if (upd::Get().state == upd::State::Ready) OnUpdateMsg();
      else upd::Download(g_wnd);
      Relayout();
      break;
    case H_REC_USE:
      SetRow(h.a, g_rows[h.a].def);
      Relayout();
      break;
    case H_REC_KEEP:
      AnswerOffer(h.s);
      Relayout();
      break;
    case H_RECHECK:
      ProbeInstall(true);
      g_status = Tw(T::win_rechecked);
      Relayout();
      break;
    case H_MORE:
    case H_ADV:
      if (!g_open.erase(h.s)) g_open.insert(h.s);
      Relayout();
      break;
    case H_START_PICK:
      g_start_pick = h.a;
      if (!g_start_party_set) g_start_party = pstf::StartPartyDefault(StartPickNow());
      Redraw();
      break;
    case H_START_PARTY:
      g_start_party = !g_start_party;
      g_start_party_set = true;
      Redraw();
      break;
    case H_START_GO: FinishStart(false); break;
    case H_START_TUNE: FinishStart(true); break;
    case H_LINK: ShellExecuteW(g_wnd, L"open", W(h.s).c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case H_NAV: SetCat(h.a); break;
    case H_THEME:
      g_theme_pref = g_theme_pref == "auto" ? "light" : g_theme_pref == "light" ? "dark" : "auto";
      UiSet("theme", g_theme_pref.c_str());
      ApplyTheme();
      break;
    case H_SAVE: DoSave(); break;
    case H_CLOSE: PostMessageW(g_wnd, WM_CLOSE, 0, 0); break;
    case H_PAGE_RESET: PageReset(); break;
    case H_APPLY_REC: ApplyRecommended(); break;
    case H_PRESET: ApplyPreset(h.a); break;
    case H_PICK_LUA: PickBaldurLua(); break;
    case H_SKIP:
      UiSet("setup_done", "1");
      g_first_run = false;
      Relayout();
      break;
    default: break;
  }
}

// New video frames / sweep positions: when nothing else waits to be painted, draw just those pictures into the back
// buffer and copy them to the window. Repainting the page under ten clips cost ~40 ms a frame when maximized.
void PaintVideosNow(const std::vector<Media*>& changed) {
  if (changed.empty()) return;
  if (!g_mem || GetUpdateRect(g_wnd, nullptr, FALSE)) {  // a paint is due anyway: it takes them along
    for (Media* m : changed) InvalidateRect(g_wnd, &m->rect, FALSE);
    return;
  }
  const double t0 = NowMs();  // g_paint_no stays: the clips not redrawn now are still on screen
  const bool rec = g_record;
  g_record = false;
  HDC dc = GetDC(g_wnd);
  {
    Graphics g(g_mem);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    for (Media* m : changed) {
      // inside the rounded frame only: its anti-aliased edge outside is the card's and stays as the full paint left it
      GraphicsPath path;
      RRPath(path, m->where, Sf(9));
      g.ResetClip();
      g.SetClip(m->clip);
      g.SetClip(&path, CombineModeIntersect);
      std::string key;
      for (auto& [k, mm] : g_media)
        if (&mm == m) key = k;
      PaintMedia(&g, *m, key.substr(0, key.find('#')), m->where, m->fid);
    }
  }
  for (Media* m : changed) {
    RECT r = m->rect;
    RECT c{static_cast<LONG>(m->clip.X), static_cast<LONG>(m->clip.Y), static_cast<LONG>(m->clip.GetRight() + 1),
           static_cast<LONG>(m->clip.GetBottom() + 1)};
    if (IntersectRect(&r, &r, &c)) BitBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, g_mem, r.left, r.top, SRCCOPY);
  }
  ReleaseDC(g_wnd, dc);
  g_record = rec;
  const double d = NowMs() - t0;
  g_pstat.ms += d;
  g_pstat.max_ms = std::max(g_pstat.max_ms, d);
  ++g_pstat.n;
}

// ---- timer: videos, before/after sweep, smooth scroll -----------------------------------------
void OnTimer() {
  bool scrolled = false;
  if (std::fabs(g_target - g_scroll) > 0.5f) {
    g_scroll += (g_target - g_scroll) * 0.35f;
    scrolled = true;
  } else if (g_scroll != g_target) {
    g_scroll = g_target;
    scrolled = true;
  }
  if (scrolled) {
    CancelEdit();
    Redraw();
    return;
  }
  const unsigned long long now = GetTickCount64();
  std::vector<Media*> changed;
  for (auto& [key, m] : g_media) {
    const bool vis = m.seen == g_paint_no && m.rect.right > m.rect.left;  // every paint draws all clips on screen
    if (!vis) {
      if (m.video && m.seen + 30 < g_paint_no) m.video.reset(), m.video_tried = false;  // far off screen: free the decoder
      continue;
    }
    if (ModalOpen() && !m.big) continue;  // the details view is open: only its own clip plays, the cards behind wait
    if (m.big && (!g_modal || key != std::string(g_modal->media) + "#big")) {
      // not the open details view's clip (closed, or another one was open): never drawn again until it opens
      m.rect = {0, 0, 0, 0};
      if (m.video) m.video.reset(), m.video_tried = false;
      continue;
    }
    bool ch = false;
    if (m.kind == MKind::Video) {
      if (!m.video && !m.video_tried) {
        m.video_tried = true;
        auto v = std::make_unique<media::Video>();
        if (v->Open(m.video_path)) m.video = std::move(v);
        else if (!m.still) m.kind = MKind::None;
      }
      if (m.video) ch = m.video->Tick(now);
    } else if (m.kind == MKind::Compare && !g_cmp_user.count(key)) {
      g_cmp[key] = 0.5f + 0.38f * static_cast<float>(std::sin(now / 1700.0));
      ch = true;
    }
    if (ch) changed.push_back(&m);
  }
  PaintVideosNow(changed);
}

// ---- window proc -----------------------------------------------------------------------------
void LayoutChildren() {
  if (!g_search) return;
  RECT rc = Client();
  SetWindowPos(g_search, nullptr, rc.right - S(112) - S(260) + S(34), S(15) + S(8), S(244) - S(42), S(20), SWP_NOZORDER);
}

LRESULT CALLBACK WndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_CREATE: return 0;
    case WM_SIZE:
      if (g_mg) {
        CancelEdit();
        LayoutChildren();
        Relayout();
      }
      return 0;
    case WM_GETMINMAXINFO: {
      auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
      mm->ptMinTrackSize = {S(900), S(560)};
      return 0;
    }
    case WM_ACTIVATE:  // back from unzipping a download: the notes follow
      if (LOWORD(wp) != WA_INACTIVE && g_wnd && ProbeFiles()) Relayout();
      break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: OnPaint(); return 0;
    case WM_TIMER: OnTimer(); return 0;
    case upd::kMsgUpdate: OnUpdateMsg(); return 0;
    case WM_DPICHANGED: return 0;
    case WM_SETTINGCHANGE:
      if (lp && wcscmp(reinterpret_cast<const wchar_t*>(lp), L"ImmersiveColorSet") == 0 && g_theme_pref == "auto") ApplyTheme();
      return 0;
    case WM_MOUSEWHEEL: {
      if (g_start_choice) return 0;
      if (ModalOpen()) {
        g_modal_scroll = std::clamp(g_modal_scroll - static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA * Sf(70), 0.f,
                                    g_modal_max);
        Redraw();
        return 0;
      }
      g_target -= static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA * Sf(80);
      ClampScroll();
      return 0;
    }
    case WM_KEYDOWN:
      if (g_start_choice) {
        if (wp == VK_RETURN) FinishStart(false);
        else if (wp == VK_ESCAPE) PostMessageW(wnd, WM_CLOSE, 0, 0);
        else if (wp == VK_LEFT || wp == VK_RIGHT) {
          g_start_pick = wp == VK_LEFT ? 0 : 1;
          if (!g_start_party_set) g_start_party = pstf::StartPartyDefault(StartPickNow());
          Redraw();
        }
        return 0;
      }
      if (wp == VK_ESCAPE) {
        if (ModalOpen()) { SetModal(nullptr); Redraw(); }
        else PostMessageW(wnd, WM_CLOSE, 0, 0);
      }
      else if (wp == 'S' && (GetKeyState(VK_CONTROL) & 0x8000)) DoSave();
      else if (wp == 'F' && (GetKeyState(VK_CONTROL) & 0x8000)) SetFocus(g_search);
      else if (ModalOpen() && (wp == VK_NEXT || wp == VK_PRIOR || wp == VK_HOME || wp == VK_END)) {
        const float page = ContentRect().Height * 0.8f;
        const float to = wp == VK_HOME ? 0.f : wp == VK_END ? g_modal_max : g_modal_scroll + (wp == VK_NEXT ? page : -page);
        g_modal_scroll = std::clamp(to, 0.f, g_modal_max);
        Redraw();
      }
      else if (wp == VK_NEXT) { g_target += ContentRect().Height * 0.9f; ClampScroll(); }
      else if (wp == VK_PRIOR) { g_target -= ContentRect().Height * 0.9f; ClampScroll(); }
      else if (wp == VK_HOME) { g_target = 0; }
      else if (wp == VK_END) { g_target = MaxScroll(); }
      return 0;
    case WM_MOUSEMOVE: {
      const float mx = static_cast<float>(static_cast<short>(LOWORD(lp))), my = static_cast<float>(static_cast<short>(HIWORD(lp)));
      if (g_drag >= 0) {
        if (g_drag_hit.k == H_SLIDER) SetSlider(g_drag_hit, mx);
        else if (g_drag_hit.k == H_SCROLL) {
          CancelEdit();
          ScrollFromMouse(my);
          Redraw();
        } else if (g_drag_hit.k == H_CMP) {
          SetCmpFromMouse(g_drag_hit, mx);
          InvalidateRect(wnd, nullptr, FALSE);
        }
        return 0;
      }
      const int hi = HitAt(mx, my);
      if (hi != g_hover) {
        const int old = g_hover;
        g_hover = hi;
        auto inv = [&](int i) {
          if (i >= 0 && i < static_cast<int>(g_hits.size())) {
            RECT r{static_cast<LONG>(g_hits[i].r.X) - 6, static_cast<LONG>(g_hits[i].r.Y) - 6,
                   static_cast<LONG>(g_hits[i].r.GetRight()) + 6, static_cast<LONG>(g_hits[i].r.GetBottom()) + 6};
            InvalidateRect(wnd, &r, FALSE);
          }
        };
        inv(old);
        inv(hi);
        // hover-scrub on a before/after
      }
      if (hi >= 0 && g_hits[hi].k == H_CMP) {
        SetCmpFromMouse(g_hits[hi], mx);
        InvalidateRect(wnd, nullptr, FALSE);
      }
      TRACKMOUSEEVENT te{sizeof(te), TME_LEAVE, wnd, 0};
      TrackMouseEvent(&te);
      return 0;
    }
    case WM_MOUSELEAVE: {
      g_hover = -1;
      Redraw();
      return 0;
    }
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT && g_hover >= 0 && g_hover < static_cast<int>(g_hits.size()) && g_hits[g_hover].enabled) {
        const HitKind k = g_hits[g_hover].k;
        SetCursor(LoadCursorW(nullptr, k == H_CMP ? IDC_SIZEWE : k == H_SCROLL || k == H_SWALLOW ? IDC_ARROW : IDC_HAND));
        return TRUE;
      }
      break;
    case WM_LBUTTONDOWN: {
      const float mx = static_cast<float>(static_cast<short>(LOWORD(lp))), my = static_cast<float>(static_cast<short>(HIWORD(lp)));
      SetFocus(wnd);
      const int hi = HitAt(mx, my);
      if (hi >= 0 && (g_hits[hi].k == H_SLIDER || g_hits[hi].k == H_CMP || g_hits[hi].k == H_SCROLL)) {
        g_drag = hi;
        g_drag_hit = g_hits[hi];
        SetCapture(wnd);
        if (g_drag_hit.k == H_SLIDER) SetSlider(g_drag_hit, mx);
        else if (g_drag_hit.k == H_SCROLL) {
          CancelEdit();
          const RectF th = ScrollThumb();
          g_sb_grab = (my >= th.Y && my <= th.GetBottom()) ? my - th.Y : th.Height / 2;  // the track: jump there
          ScrollFromMouse(my);
          Redraw();
        } else SetCmpFromMouse(g_drag_hit, mx), Redraw();
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      const float mx = static_cast<float>(static_cast<short>(LOWORD(lp))), my = static_cast<float>(static_cast<short>(HIWORD(lp)));
      if (g_drag >= 0) {
        g_drag = -1;
        ReleaseCapture();
        Redraw();
        return 0;
      }
      OnClick(HitAt(mx, my), mx);
      return 0;
    }
    case WM_COMMAND:
      if (reinterpret_cast<HWND>(lp) == g_search && HIWORD(wp) == EN_CHANGE) {
        wchar_t buf[256];
        GetWindowTextW(g_search, buf, 256);
        g_search_text = buf;
        g_scroll = g_target = 0;
        Relayout();
      }
      return 0;
    case WM_APP + 1:
      if (g_edit) CommitEdit(g_edit_row, g_edit_lo, g_edit_hi);
      return 0;
    case WM_CTLCOLOREDIT: {
      HDC dc = reinterpret_cast<HDC>(wp);
      const bool searchbox = reinterpret_cast<HWND>(lp) == g_search;
      const DWORD bgc = searchbox ? P->card : P->bg;
      SetTextColor(dc, RGB((P->text >> 16) & 255, (P->text >> 8) & 255, P->text & 255));
      SetBkColor(dc, RGB((bgc >> 16) & 255, (bgc >> 8) & 255, bgc & 255));
      static HBRUSH b1 = nullptr, b2 = nullptr;
      static DWORD c1 = ~0u, c2 = ~0u;
      HBRUSH& b = searchbox ? b1 : b2;
      DWORD& c = searchbox ? c1 : c2;
      if (c != bgc) {
        if (b) DeleteObject(b);
        b = CreateSolidBrush(RGB((bgc >> 16) & 255, (bgc >> 8) & 255, bgc & 255));
        c = bgc;
      }
      return reinterpret_cast<LRESULT>(b);
    }
    case WM_CLOSE:
      if (g_start_choice) {
        CloseStart();
        DestroyWindow(wnd);
      } else if (ConfirmClose()) DestroyWindow(wnd);
      return 0;
    case WM_DESTROY:
      g_gone = true;
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(wnd, msg, wp, lp);
}

bool SaveShot(HWND w, const std::wstring& path) {
  RECT rc;
  GetWindowRect(w, &rc);
  const int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
  HDC wdc = GetDC(w);
  HDC mem = CreateCompatibleDC(wdc);
  BITMAPINFO bi{};
  bi.bmiHeader = {sizeof(BITMAPINFOHEADER), cw, ch, 1, 32, BI_RGB};
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HGDIOBJ old = SelectObject(mem, bmp);
  if (!PrintWindow(w, mem, PW_RENDERFULLCONTENT)) PrintWindow(w, mem, 0);
  GdiFlush();
  const DWORD size = static_cast<DWORD>(cw) * 4 * ch;
  BITMAPFILEHEADER fh{0x4D42, sizeof(fh) + sizeof(BITMAPINFOHEADER) + size, 0, 0, sizeof(fh) + sizeof(BITMAPINFOHEADER)};
  std::ofstream f(pstf::plat::Local(path), std::ios::binary);
  f.write(reinterpret_cast<const char*>(&fh), sizeof(fh));
  f.write(reinterpret_cast<const char*>(&bi.bmiHeader), sizeof(BITMAPINFOHEADER));
  f.write(static_cast<const char*>(bits), size);
  SelectObject(mem, old);
  DeleteObject(bmp);
  DeleteDC(mem);
  ReleaseDC(w, wdc);
  return static_cast<bool>(f);
}

}  // namespace

int Run(HINSTANCE inst, int show, const std::wstring& shot, const std::string& page, const std::string& theme, int scroll,
        const std::string& search, const std::vector<POINT>& clicks) {
  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);
  media::Startup();
  HDC dc = GetDC(nullptr);
  g_dpi = GetDeviceCaps(dc, LOGPIXELSX);
  ReleaseDC(nullptr, dc);

  // rows by id, keys no feature claims
  g_idx.clear();
  for (int i = 0; i < static_cast<int>(g_rows.size()); ++i) g_idx[g_rows[i].Id()] = i;
  {
    std::vector<pstf::IniEntry> entries = pstf::ParseIniEntries(g_tmpl);
    g_entries = entries;
    g_unclaimed.clear();
    g_adv.clear();
    for (const std::string& id : pstf::UnclaimedIds(entries)) {
      g_unclaimed.push_back(g_idx[id]);
      g_adv[pstf::AdvancedCategory(id)].push_back(g_idx[id]);
    }
  }
  g_theme_pref = theme.empty() ? UiGet("theme", "auto") : theme;
  g_first_run = UiGet("setup_done", "0") != "1" && g_lua_found;
  g_mbmp = std::make_unique<Bitmap>(1, 1, PixelFormat32bppARGB);
  g_mg = std::make_unique<Graphics>(g_mbmp.get());
  g_mg->SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
  MakeFonts();

  g_icon_big = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
  g_icon_small = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
  HICON logo = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 64, 64, 0));
  if (logo) g_logo = Bitmap::FromHICON(logo);

  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = L"PstForeverConfig2";
  wc.hIcon = g_icon_big;
  wc.hIconSm = g_icon_small;
  RegisterClassExW(&wc);
  const int def_w = g_start_choice ? 1000 : 1180, def_h = g_start_choice ? 640 : 760;
  g_wnd = CreateWindowExW(0, wc.lpszClassName, Tw(T::win_title).c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                          CW_USEDEFAULT, S(g_size_w ? g_size_w : def_w), S(g_size_h ? g_size_h : def_h), nullptr, nullptr, inst, nullptr);
  g_search = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, g_wnd, nullptr, inst, nullptr);
  {
    LOGFONTW lf{};
    NONCLIENTMETRICSW ncm{sizeof(ncm)};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    lf = ncm.lfMessageFont;
    lf.lfHeight = -S(14);
    SendMessageW(g_search, WM_SETFONT, reinterpret_cast<WPARAM>(CreateFontIndirectW(&lf)), TRUE);
    static const std::wstring cue = Tw(T::win_search_cue);
    SendMessageW(g_search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));
  }
  if (g_first_run) g_cat = 0;
  if (g_start_choice) ShowWindow(g_search, SW_HIDE);  // back with I'll configure it myself
  if (!page.empty()) {
    const auto& cats = pstf::Categories();
    for (int i = 0; i < static_cast<int>(cats.size()); ++i)
      if (page == cats[i].id) g_cat = i;
  }
  if (g_open_adv)
    for (const auto& c : pstf::Categories()) g_open.insert(std::string("adv:") + c.id);
  if (!g_open_feature.empty()) SetModal(pstf::FindFeature(g_open_feature));
  if (!search.empty()) {
    g_search_text = W(search);
    SetWindowTextW(g_search, g_search_text.c_str());
  }
  LayoutChildren();
  ApplyTheme();
  UpdateTitle();
  ShowWindow(g_wnd, !g_bench.empty() && !g_size_w ? SW_SHOWMAXIMIZED : !g_bench.empty() ? SW_SHOWNOACTIVATE : shot.empty() ? show : SW_SHOWNOACTIVATE);
  UpdateWindow(g_wnd);
  Relayout();
  g_scroll = g_target = std::min(static_cast<float>(scroll), MaxScroll());
  SetTimer(g_wnd, 1, 30, nullptr);  // Windows rounds it up to 2 ticks of 15.6 ms: ~32 a second for 30 fps clips
  if (GetEnvironmentVariableW(L"PSTF_FAKE_VERSION", nullptr, 0)) upd::Check(g_wnd, true);  // probe: see the band in a --shot
#ifdef _WIN32
  if (g_start_choice && shot.empty()) SetForegroundWindow(g_wnd);  // the game started it: it is in front of nothing yet
#endif
  if (shot.empty() && g_bench.empty() && !g_start_choice) {
    upd::CleanupOld(g_game);
    // ask GitHub once a day when the window opens (the header button asks any time)
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    const std::string day = std::to_string(((static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime) / 864000000000ull);
    if (UiGet("update_day", "") != day && UiGet("update_check", "1") == "1") {
      UiSet("update_day", day.c_str());
      upd::Check(g_wnd, false);
    }
  }

  int code = 0;
  if (!g_bench.empty()) {
    code = RunBench();
    DestroyWindow(g_wnd);
  } else if (!shot.empty()) {
    auto pump = [](DWORD ms) {  // let it paint; videos need a few frames
      for (DWORD t0 = GetTickCount(); GetTickCount() - t0 < ms;) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        Sleep(10);
      }
    };
    pump(700);
    // PSTF_FAKE_VERSION: wait for GitHub, so the picture has the band and its notes (10 s at most)
    for (int i = 0; i < 100 && (upd::Get().state == upd::State::Checking || (upd::Get().state == upd::State::Available && !upd::Get().notes_done)); ++i)
      pump(100);
    if (g_open_feature == "whats_new" && upd::Get().notes) SetModal(nullptr, true), g_modal_scroll = static_cast<float>(scroll);
    for (const POINT& c : clicks) {  // --click X,Y: a real click at that client point (the hit test, as a hand would)
      if (g_gone) break;
      const LPARAM lp = MAKELPARAM(c.x, c.y);
      SendMessageW(g_wnd, WM_MOUSEMOVE, 0, lp);
      SendMessageW(g_wnd, WM_LBUTTONDOWN, MK_LBUTTON, lp);
      SendMessageW(g_wnd, WM_LBUTTONUP, 0, lp);
      pump(250);
    }
    if (!g_gone) {
      pump(700);
      RedrawWindow(g_wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
      code = SaveShot(g_wnd, shot) ? 0 : 4;
      DestroyWindow(g_wnd);
    }
  } else {
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0)) {
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
  }
  g_scaled.clear();
  g_media.clear();
  g_mg.reset();
  g_mbmp.reset();
  delete g_logo;
  g_logo = nullptr;
  F = Fonts{};
  media::Shutdown();
  return code;
}

}  // namespace ui
