// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/options/options_view.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "core/foe_items.h"
#include "core/options_catalog.h"
#include "core/presets.h"
#include "core/text_en.h"
#include "modules/options/ui_atlas.h"

namespace pstf::options {
namespace {

// engine text colours are 0xBBGGRR
constexpr uint32_t Bgr(uint32_t rgb) { return ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF); }
constexpr uint32_t kIvory = Bgr(0xEDE2C8), kTan = Bgr(0xC8B48C), kDim = Bgr(0x9A8A6C), kGold = Bgr(0xE8C47E),
                   kOrange = Bgr(0xF0A462), kVerdText = Bgr(0x98D6BE), kRedText = Bgr(0xEC9078),
                   kOptText = Bgr(0xD8BC88), kButton = Bgr(0xDEF6F8);

constexpr uint32_t kOffText = Bgr(0x6C665C);  // a control that needs another switch
constexpr float kHeader = 66, kFooter = 62, kPad = 14;
constexpr float kOffer = 58;  // the strip of a changed recommendation, under the header
constexpr float kCardH = 52, kSubH = 32, kNumH = 36, kGap = 6;
// The game's own button click. BG's GAM_09 is not in Torment: asking for it plays nothing.
constexpr const char* kClick = "int_10";

std::string DetailsText(const std::string& blurb, const std::string& details) {
  std::string out = blurb;
  if (details.empty()) return out;
  out += "\n";
  size_t a = 0;
  while (a <= details.size()) {
    size_t b = details.find('\n', a);
    if (b == std::string::npos) b = details.size();
    const std::string line = details.substr(a, b - a);
    if (line.rfind("# ", 0) == 0) out += "\n^$" + line.substr(2) + "^-";
    else if (line.rfind("- ", 0) == 0) out += "\n  - " + line.substr(2);
    else out += "\n" + line;
    a = b + 1;
  }
  return out;
}

Shape Fill(Rect r, float radius, uint32_t top, uint32_t bottom = 0) {
  Shape s;
  s.r = r, s.radius = radius, s.top = top, s.bottom = bottom ? bottom : top;
  return s;
}

Shape Sprite(const char* name, Rect r, float k, uint32_t tint = 0xFFFFFFFF, bool tile = true) {
  Shape s;
  s.r = r, s.sprite = SpriteIndex(name), s.k = k, s.tint = tint, s.tile = tile;
  return s;
}

// A NORMBUTT-like piece stretched to h: its caps keep their shape.
Shape Bar(const char* name, Rect r, uint32_t tint = 0xFFFFFFFF) {
  const int i = SpriteIndex(name);
  const float k = i >= 0 ? r.h / float(kAtlas[i].h) : 0.5f;
  return Sprite(name, r, k, tint, false);
}

// A gem, knob or arrow centred in a box, keeping its aspect.
Shape Icon(const char* name, Rect box, uint32_t tint = 0xFFFFFFFF) {
  const int i = SpriteIndex(name);
  if (i < 0) return Sprite(name, box, 1, tint, false);
  const float k = std::min(box.w / float(kAtlas[i].w), box.h / float(kAtlas[i].h));
  const float w = kAtlas[i].w * k, h = kAtlas[i].h * k;
  return Sprite(name, {std::floor(box.x + (box.w - w) / 2), std::floor(box.y + (box.h - h) / 2), w, h}, k, tint, false);
}

uint32_t Grey(float f) {
  const uint32_t c = uint32_t(std::clamp(f, 0.0f, 1.0f) * 255);
  return 0xFF000000 | (c << 16) | (c << 8) | c;
}

float Approx(const std::string& s, float pt) { return float(s.size()) * pt * 0.5f; }

}  // namespace

int SpriteIndex(const char* name) {
  for (size_t i = 0; i < sizeof kAtlas / sizeof kAtlas[0]; ++i)
    if (std::strcmp(kAtlas[i].name, name) == 0) return int(i);
  return -1;
}

int SlotCount(char group) {
  switch (group) {
    case 'H': return 1;
    case 'T': return 1;
    case 'N': return 18;
    case 'C': return 16;
    case 'L': return 44;
    case 'R': return 20;
    case 'M': return (foe::kItemCount + 1) * foe::kBands + 8;  // the table of enemy items, its band titles below
    case 'K': return 6;
    case 'P': return 16;
    case 'B': return 1;
    default: return 0;
  }
}

std::vector<PageView> BuildPages(const std::vector<IniEntry>& entries) {
  std::map<std::string, const IniEntry*> by;
  for (const IniEntry& e : entries) by[e.Id()] = &e;
  const auto rows = OptionPages(entries);
  std::vector<PageView> out;
  for (const Category& c : Categories()) {
    PageView p{c.id, c.title, c.blurb, {}};
    if (std::string_view(c.id) == "start")
      for (Preset pr : Presets()) {
        FeatureView fv;
        fv.id = PresetId(pr), fv.title = PresetTitle(pr), fv.blurb = PresetBlurb(pr), fv.details = PresetDetails(pr);
        fv.badge = pr == Preset::Recommended ? Badge::Recommended : Badge::Optional;
        fv.has_switch = true, fv.is_preset = true;
        for (const auto& [id, val] : PresetValues(pr, entries)) {
          IniMap one{{"v", val}};
          fv.preset.emplace_back(id, IniInt(one, "v", 0));
        }
        p.features.push_back(std::move(fv));
      }
    for (const Feature* f : FeaturesOf(c.id)) {
      const auto it = by.find(f->id);
      const bool lua = IsPanelLuaKey(f->id);  // a Baldur.lua switch the panel shows (off in a fresh install)
      if (it == by.end() && !lua) continue;   // other Baldur.lua rows, actions
      FeatureView fv;
      fv.id = f->id, fv.title = f->title, fv.blurb = f->blurb, fv.media = f->media, fv.preview = f->preview;
      fv.need = f->need;
      fv.badge = BadgeFor(f->rec, lua ? "0" : it->second->value);
      fv.has_switch = lua || it->second->kind == IniKind::Bool;
      fv.details = f->details;  // the ini comment is written for developers
      for (const SubKey& s : f->subs)
        if (const OptRow* r = FindRow(rows, s.id)) fv.rows.push_back(*r);
      for (const TuneKey& t : f->tune)
        if (const OptRow* r = FindRow(rows, t.id)) fv.rows.push_back(*r);
      if (!fv.has_switch && fv.rows.empty()) continue;
      for (OptRow& r : fv.rows) r.indent = 1;
      p.features.push_back(std::move(fv));
    }
    if (!p.features.empty()) out.push_back(std::move(p));
  }
  return out;
}

int View::PageOf(const std::string& id) const {
  for (size_t i = 0; i < pages_.size(); ++i)
    if (pages_[i].id == id) return int(i);
  return -1;
}

Rect View::HitRect(const std::string& id) const {
  for (const Hit& h : hits_)
    if (h.id == id) return h.r;
  return {};
}

void View::Open(int page) {
  if (page >= 0 && page < int(pages_.size()) && page != page_) page_ = page, sel_ = 0, scroll_ = 0;
  press_.clear(), drag_.clear();
  was_held_ = true;  // the click that opened the window is not a click in it
  touched_ms_ = -1e9;
}

Frame View::Build(const Input& in, const Values& v) {
  Frame f;
  if (pages_.empty()) return f;
  // ---- layout ----
  const float W = std::min(in.sw - 24, 1320.0f), H = std::min(in.sh - 24, 840.0f);
  const Rect panel{std::floor((in.sw - W) / 2), std::floor((in.sh - H) / 2), W, H};
  const Rect header{panel.x, panel.y, W, kHeader}, foot{panel.x, panel.Bottom() - kFooter, W, kFooter};
  const float top = header.Bottom() + 10 + (v.offers.empty() ? 0 : kOffer + 8), bottom = foot.y - 6, body = bottom - top;
  const float sidew = W < 1100 ? 178 : 214;
  const Rect side{panel.x + kPad, top, sidew, body};
  const float rest = W - sidew - kPad * 4, mw = std::floor(rest * 0.45f);
  const Rect mid{side.Right() + kPad, top, mw, body};
  const Rect right{mid.Right() + kPad, top, panel.Right() - kPad - (mid.Right() + kPad), body};

  page_ = std::clamp(page_, 0, int(pages_.size()) - 1);
  auto sound = [&f](const char* res) { f.actions.push_back({Action::Sound, res, 0}); };
  auto set = [&f](const std::string& id, int value) { f.actions.push_back({Action::Set, id, value}); };

  // ---- the mouse, against the last frame's targets ----
  std::string hover;
  for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
    if (it->r.Has(in.mx, in.my)) {
      hover = it->id;
      break;
    }
  const bool pressed = in.held && !was_held_, released = !in.held && was_held_;
  was_held_ = in.held;
  {
    const PageView& page = pages_[page_];
    sel_ = std::clamp(sel_, 0, int(page.features.size()) - 1);
    auto row_of = [&](const std::string& id) -> const OptRow* {
      const FeatureView& fv = page.features[sel_];
      const int k = std::atoi(id.c_str() + id.find(':') + 1);
      return k >= 0 && k < int(fv.rows.size()) ? &fv.rows[k] : nullptr;
    };
    auto slider_value = [&](const std::string& id) {
      const OptRow* r = row_of(id);
      const Rect t = HitRect(id);
      if (!r || t.w <= 20) return -1.0f;
      const float u = std::clamp((in.mx - t.x - 10) / (t.w - 20), 0.0f, 1.0f);
      const float raw = float(r->lo) + u * float(r->hi - r->lo);
      const int step = std::max(1, r->step);
      return float(std::clamp(r->lo + int(std::lround((raw - r->lo) / step)) * step, r->lo, r->hi));
    };
    if (pressed) {
      press_ = hover;
      if (hover.rfind("sld:", 0) == 0) drag_ = hover, drag_value_ = slider_value(hover);
      else if (hover == "split") drag_ = hover;
    }
    if (in.held && !drag_.empty()) {
      if (drag_ == "split") {
        const Rect r = HitRect("split");
        if (r.w > 0) split_ = std::clamp((in.mx - r.x) / r.w, 0.0f, 1.0f);
        touched_ms_ = in.ms;
      } else {
        drag_value_ = slider_value(drag_);
      }
    }
    if (released) {
      if (drag_.rfind("sld:", 0) == 0) {
        const OptRow* r = row_of(drag_);
        if (r && drag_value_ >= 0 && int(drag_value_) != v.get(r->id)) set(r->id, int(drag_value_)), sound(kClick);
      } else if (!press_.empty() && press_ == hover) {
        const std::string& h = hover;
        const int k = std::atoi(h.c_str() + h.find(':') + 1);
        if (h.rfind("nav:", 0) == 0 && k != page_) {
          page_ = k, sel_ = 0, scroll_ = 0;
          sound(kClick);
        } else if (h.rfind("card:", 0) == 0) {
          if (k != sel_) sel_ = k, sound(kClick);
        } else if (h.rfind("tog:", 0) == 0 && page.features[k].is_preset) {
          const FeatureView& fv = page.features[k];  // sets every key that differs; a lit gem stays lit
          std::vector<std::pair<std::string, int>> diff;
          for (const auto& [id, val] : fv.preset)
            if (v.get(id) != val) diff.emplace_back(id, val);
          f.actions.push_back({Action::Preset, fv.id, int(diff.size())});
          for (const auto& [id, val] : diff) set(id, val);
          sound(diff.empty() ? kClick : "int_01");
          sel_ = k;
        } else if (h.rfind("tog:", 0) == 0) {
          const FeatureView& fv = page.features[k];
          const int nv = v.get(fv.id) ? 0 : 1;
          set(fv.id, nv);
          sound(nv ? "int_01" : "int_02");
          sel_ = k;
        } else if (h.rfind("sub:", 0) == 0) {
          if (const OptRow* r = row_of(h)) {
            const int nv = v.get(r->id) ? 0 : 1;
            set(r->id, nv);
            sound(nv ? "int_01" : "int_02");
          }
        } else if (h == "up") {
          --scroll_;
          sound(kClick);
        } else if (h == "down") {
          ++scroll_;
          sound(kClick);
        } else if (h == "done") {
          f.actions.push_back({Action::Close, "", 0});
        } else if ((h == "rec_use" || h == "rec_keep") && !v.offers.empty()) {
          f.actions.push_back({h == "rec_use" ? Action::UseRec : Action::KeepRec, v.offers[0].id, 0});
          sound(kClick);
        } else if (h == "window") {
          f.actions.push_back({Action::Window, "", 0});
          sound(kClick);
        } else if (h == "reset") {
          if (in.ms - reset_armed_ms_ < 4000) {
            for (const FeatureView& fv : page.features) {
              if (fv.is_preset) continue;  // the Start page: its presets are not settings
              if (fv.has_switch && v.get(fv.id) != v.def(fv.id)) set(fv.id, v.def(fv.id));
              for (const OptRow& r : fv.rows)
                if (v.get(r.id) != v.def(r.id)) set(r.id, v.def(r.id));
            }
            reset_armed_ms_ = -1e9;
          } else {
            reset_armed_ms_ = in.ms;
          }
          sound(kClick);
        }
      }
      press_.clear(), drag_.clear();
    }
  }
  std::map<std::string, int> fresh;  // values just set show at once
  for (const Action& a : f.actions)
    if (a.kind == Action::Set) fresh[a.id] = a.value;
  auto get = [&](const std::string& id) { return fresh.count(id) ? fresh[id] : v.get(id); };
  auto preset_on = [&](const FeatureView& fv) {
    for (const auto& [id, val] : fv.preset)
      if (get(id) != val) return false;
    return true;
  };

  // what another switch being off takes away
  auto blocked = [&](const std::string& id) {
    return BlockedBy(id, [&](const std::string& k) {
      for (const PageView& p : pages_)
        for (const FeatureView& fv : p.features) {
          if (fv.id == k) return get(k);
          for (const OptRow& r : fv.rows)
            if (r.id == k) return get(k);
        }
      return 1;  // not a key of this window
    });
  };
  const PageView& pg = pages_[page_];
  sel_ = std::clamp(sel_, 0, int(pg.features.size()) - 1);
  const FeatureView& feat = pg.features[sel_];
  if (in.wheel && mid.Has(in.mx, in.my)) scroll_ -= in.wheel;
  hits_.clear();
  auto hit = [this](const std::string& id, Rect r) { hits_.push_back({id, r}); };
  std::map<char, int> used;
  auto text = [&](char g, Rect r, uint32_t bgr, const std::string& t) {
    if (t.empty()) return;
    if (used[g] >= SlotCount(g)) {
      ++f.dropped;
      return;
    }
    ++used[g];
    f.texts.push_back({g, r, bgr, t});
  };
  auto button = [&](const std::string& id, Rect r, const std::string& label) {
    const bool hov = hover == id, down = hov && in.held && press_ == id;
    f.shapes.push_back(Bar(down ? "button1" : (hov ? "button2" : "button0"), r));
    text('K', r, kButton, label);
    hit(id, r);
  };

  // ---- backdrop, the panel, header and footer bands ----
  f.shapes.push_back(Fill({0, 0, in.sw, in.sh}, 0, 0xB0000000));
  {
    Shape sh = Fill(panel, 12, 0);
    sh.shadow = 30, sh.shadow_a = 0.7f;
    f.shapes.push_back(sh);
    f.shapes.push_back(Sprite("stone", panel, 0.9f));
  }
  const Rect band{panel.x + 12, panel.y + 10, W - 24, kHeader - 14}, fband{panel.x + 12, foot.y + 4, W - 24, kFooter - 14};
  for (const Rect& b : {band, fband}) {  // Beamdog's riveted plaque, caps kept, the middle mirror-tiled
    const int pi = SpriteIndex("plaque");
    f.shapes.push_back(Sprite("plaque", b, pi >= 0 ? b.h / float(kAtlas[pi].h) : 0.5f, Grey(0.9f)));
  }
  {  // the icon sits on the plaque's round left end like a boss (same centre), the title centred on the plate
    const float d = band.h + 6, cx = band.x + band.h / 2, cy = band.y + band.h / 2;
    f.shapes.push_back(Icon("appicon", {std::floor(cx - d / 2), std::floor(cy - d / 2), d, d}));
    text('H', {band.x + band.h + 14, cy - 16, 640, 32}, kGold, Tx(T::panel_title));
  }
  int pending = 0;
  std::set<std::string> counted;
  for (const PageView& p : pages_)
    for (const FeatureView& fv : p.features) {
      if (fv.is_preset) continue;
      if (fv.has_switch && counted.insert(fv.id).second && v.pending(fv.id)) ++pending;
      for (const OptRow& r : fv.rows)
        if (counted.insert(r.id).second && v.pending(r.id)) ++pending;
    }
  if (pending) {
    const std::string t = pending == 1 ? Tx(T::panel_pending_one) : Txf(T::panel_pending_many, {std::to_string(pending)});
    text('R', {header.Right() - 30 - Approx(t, 13) - 40, band.y + band.h / 2 - 13, Approx(t, 13) + 40, 26}, kOrange, t);
  }

  // ---- a recommendation this build changed ----
  if (!v.offers.empty()) {
    const RecOffer& o = v.offers[0];
    const Rect r{panel.x + kPad, header.Bottom() + 8, W - 2 * kPad, kOffer};
    f.shapes.push_back(Sprite("stone", r, 0.42f));
    Shape g = Fill({r.x + 3, r.y + 3, r.w - 6, r.h - 6}, 5, 0);
    g.glow = 0x50E0B068, g.glow_w = 12, g.border = 0xA0E0B068, g.border_w = 1;
    f.shapes.push_back(g);
    const float bw = 130, tw = r.w - 2 * (bw + 10) - 40;
    text('L', {r.x + 18, r.y + 8, tw, 20}, kIvory, o.head);
    text('L', {r.x + 18, r.y + 30, tw, 20}, kTan, o.why);
    button("rec_keep", {r.Right() - 14 - 2 * bw - 10, r.y + 10, bw, 38}, Tx(T::change_keep));
    button("rec_use", {r.Right() - 14 - bw, r.y + 10, bw, 38}, Tx(T::change_use));
  }

  // ---- page list ----
  {
    f.shapes.push_back(Sprite("stone", side, 0.5f, Grey(0.8f)));
    float y = side.y + 12;
    const float pitch = std::min(40.0f, std::floor((side.h - 16) / float(pages_.size())));  // a low screen: closer rows
    for (size_t i = 0; i < pages_.size(); ++i) {
      const Rect r{side.x + 10, y, side.w - 20, pitch - 4};
      const std::string id = "nav:" + std::to_string(i);
      const bool on = int(i) == page_, hov = hover == id;
      f.shapes.push_back(Bar(on ? "button2" : (hov && in.held ? "button1" : "button0"), r, on || hov ? 0xFFFFFFFF : Grey(0.82f)));
      text('N', {r.x + 8, r.y, r.w - 16, r.h}, on ? Bgr(0xFFFFFF) : kButton, pages_[i].title);
      hit(id, r);
      y += pitch;
    }
  }

  // ---- feature cards ----
  struct Row {
    int kind;  // 0 card, 1 sub switch, 2 number
    int feature, row;
    float h;
  };
  std::vector<Row> rows;
  for (size_t i = 0; i < pg.features.size(); ++i) {
    rows.push_back({0, int(i), -1, kCardH});
    if (int(i) == sel_)
      for (size_t k = 0; k < pg.features[i].rows.size(); ++k)
        rows.push_back({pg.features[i].rows[k].num ? 2 : 1, int(i), int(k), pg.features[i].rows[k].num ? kNumH : kSubH});
  }
  text('L', {mid.x + 4, mid.y, mid.w - 8, 40}, kTan, pg.blurb);
  const Rect list{mid.x, mid.y + 46, mid.w, mid.h - 46};
  {
    auto gap = [](const Row& r) { return r.kind == 0 ? kGap : 2.0f; };
    float total = 0;
    for (const Row& r : rows) total += r.h + gap(r);
    int max_scroll = 0;
    if (total > list.h) {
      float tail = 0;
      for (int i = int(rows.size()) - 1; i >= 0; --i) {
        tail += rows[i].h + gap(rows[i]);
        if (tail > list.h) {
          max_scroll = i + 1;
          break;
        }
      }
    }
    int sel_row = 0, sel_end = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
      if (rows[i].feature == sel_ && rows[i].kind == 0) sel_row = int(i);
      if (rows[i].feature == sel_) sel_end = int(i);
    }
    if (released && (hover.rfind("card:", 0) == 0 || hover.rfind("tog:", 0) == 0)) {  // the open card comes into view
      if (sel_row < scroll_) scroll_ = sel_row;
      float h = 0;
      for (int i = scroll_; i <= sel_end && i < int(rows.size()); ++i) h += rows[i].h + gap(rows[i]);
      while (h > list.h && scroll_ < sel_row) h -= rows[scroll_].h + gap(rows[scroll_]), ++scroll_;
    }
    scroll_ = std::clamp(scroll_, 0, max_scroll);
    const bool bar = max_scroll > 0;
    if (bar) {  // the game's scroll bar: arrows, the rod, the brass thumb
      const Rect up{list.Right() - 18, list.y, 18, 20}, dn{list.Right() - 18, list.Bottom() - 20, 18, 20};
      f.shapes.push_back(Sprite("scroll_bar", {list.Right() - 15, up.Bottom(), 12, dn.y - up.Bottom()}, 0.5f));
      const float u = float(scroll_) / float(max_scroll), th = 14;
      f.shapes.push_back(Icon("scroll_thumb", {list.Right() - 18, up.Bottom() + u * (dn.y - up.Bottom() - th), 18, th}));
      f.shapes.push_back(Icon(hover == "up" ? "scroll_up1" : "scroll_up0", up));
      f.shapes.push_back(Icon(hover == "down" ? "scroll_down1" : "scroll_down0", dn));
      hit("up", up), hit("down", dn);
    }
    float y = list.y;
    const float cw = list.w - (bar ? 24 : 0);
    for (size_t i = size_t(scroll_); i < rows.size(); ++i) {
      const Row& row = rows[i];
      if (y + row.h > list.Bottom() + 0.5f) break;
      const FeatureView& fv = pg.features[row.feature];
      if (row.kind == 0) {
        const Rect r{list.x, y, cw, row.h};
        const std::string id = "card:" + std::to_string(row.feature), tid = "tog:" + std::to_string(row.feature);
        const bool on = row.feature == sel_, hov = hover == id || hover == tid;
        f.shapes.push_back(Sprite("stone", r, 0.42f, on ? Grey(1.0f) : (hov ? Grey(0.94f) : Grey(0.8f))));
        if (on) {  // a bronze glow inside the rust edge
          Shape g = Fill({r.x + 3, r.y + 3, r.w - 6, r.h - 6}, 5, 0);
          g.glow = 0x50E0B068, g.glow_w = 12, g.border = 0xA0E0B068, g.border_w = 1;
          f.shapes.push_back(g);
        }
        hit(id, r);
        const bool live = fv.is_preset || v.live(fv.id), pend = !fv.is_preset && v.pending(fv.id);
        const Blocker block = fv.is_preset ? Blocker{} : blocked(fv.id);
        const bool off = !block.id.empty(), in_use = fv.is_preset && preset_on(fv);
        text('C', {r.x + 16, r.y + 5, r.w - 100, 22}, off ? kOffText : (on ? kIvory : kTan), fv.title + (fv.has_switch && !live ? " *" : ""));
        const char* bt = BadgeText(fv.badge);
        const uint32_t bc = fv.badge == Badge::Recommended ? kVerdText : (fv.badge == Badge::NotRecommended ? kRedText : kOptText);
        const float bw = Approx(bt, 11) + 6;
        text('P', {r.x + 16, r.y + 28, bw, 18}, bc, bt);
        std::string note;
        uint32_t nc = kDim;
        if (off) note = block.text, nc = kOrange;
        else if (in_use) note = Tx(T::preset_in_use), nc = kVerdText;
        else if (!v.need_met(fv.need)) note = Tx(T::panel_needs_download), nc = kOrange;
        else if (pend) note = Tx(T::panel_restart_to_apply), nc = kOrange;
        text('L', {r.x + 22 + bw, r.y + 28, r.w - bw - 110, 18}, nc, note);
        if (fv.has_switch) {
          const bool val = fv.is_preset ? in_use : get(fv.id) != 0, th = hover == tid;
          f.shapes.push_back(Icon(val ? (th ? "gem1" : "gem2") : (th ? "gem3" : "gem0"), {r.Right() - 52, r.y + 8, 36, 36}));
          if (off) f.shapes.back().tint = Grey(0.4f);
          else hit(tid, {r.Right() - 60, r.y, 56, r.h});
        }
        y += row.h + kGap;
      } else {
        const OptRow& o = fv.rows[row.row];
        const Rect r{list.x + 14, y, cw - 14, row.h};
        f.shapes.push_back(Sprite("stone", r, 0.3f, Grey(0.62f)));
        const bool live = v.live(o.id), pend = v.pending(o.id);
        const Blocker block = blocked(o.id);
        const bool off = !block.id.empty();
        std::string label = o.label + (live ? "" : " *");
        // the reason, unless the card above already says it or is itself the switch that is off
        if (off && block.id != fv.id && block.text != blocked(fv.id).text) label += " (" + block.text + ")";
        const uint32_t lc = off ? kOffText : (pend ? kOrange : kTan);
        const std::string id = (row.kind == 1 ? "sub:" : "sld:") + std::to_string(row.row);
        if (row.kind == 1) {
          text('L', {r.x + 14, r.y, r.w - 70, r.h}, lc, label);
          const bool val = get(o.id) != 0, th = hover == id;
          f.shapes.push_back(Icon(val ? (th ? "gem1" : "gem2") : (th ? "gem3" : "gem0"), {r.Right() - 42, r.y + 3, 26, 26}));
          if (off) f.shapes.back().tint = Grey(0.4f);
          else hit(id, r);
        } else {
          const float lw = std::floor(r.w * 0.40f);
          text('L', {r.x + 14, r.y, lw - 14, r.h}, lc, label);
          const bool dragging = drag_ == id, hov = hover == id || dragging;
          const int val = dragging && drag_value_ >= 0 ? int(drag_value_) : get(o.id);
          const Rect track{r.x + lw + 4, r.y + r.h / 2 - 9, r.w - lw - 92, 18};
          const float u = o.hi > o.lo ? std::clamp(float(val - o.lo) / float(o.hi - o.lo), 0.0f, 1.0f) : 0;
          f.shapes.push_back(Bar("track", track));
          if (off) f.shapes.back().tint = Grey(0.45f);
          const float kx = track.x + 10 + u * (track.w - 20);
          f.shapes.push_back(Icon(hov ? "knob1" : "knob0", {kx - 13, r.y + 2, 26, r.h - 4}));
          if (off) f.shapes.back().tint = Grey(0.4f);
          text('R', {track.Right() + 6, r.y, r.Right() - track.Right() - 14, r.h}, off ? kOffText : (dragging ? kIvory : kGold),
               OptionValueName(o.id, val).empty() ? FormatValue(val, o.unit) : OptionValueName(o.id, val));
          if (!off) hit(id, {track.x - 4, r.y, track.w + 8, r.h});
        }
        y += row.h + 2;
        if (i + 1 >= rows.size() || rows[i + 1].kind == 0) y += kGap - 2;
      }
    }
  }

  // ---- the selected feature: preview, title, what it does ----
  {
    float y = right.y;
    if (feat.preview != Preview::None && !feat.media.empty()) {
      float pw = right.w, ph = std::floor(pw * 9 / 16);
      const float cap = std::floor(right.h * 0.50f);
      if (ph > cap) ph = cap, pw = std::floor(ph * 16 / 9);
      const Rect frame{right.x + std::floor((right.w - pw) / 2), y, pw, ph};
      f.shapes.push_back(Sprite("bezel", frame, 0.7f));
      const Rect pic{frame.x + 10, frame.y + 10, frame.w - 20, frame.h - 20};
      f.preview.r = pic;
      if (feat.preview == Preview::Video) f.preview.video = feat.media + ".mp4";
      else if (feat.preview == Preview::Compare) f.preview.still = feat.media + "_before.jpg", f.preview.after = feat.media + "_after.jpg";
      else f.preview.still = feat.media + ".jpg";
      if (in.media_ready) {
        Shape p = Fill(pic, 3, 0xFF000000);
        p.tex = 0;
        if (feat.preview == Preview::Compare) {
          if (in.ms - touched_ms_ > 5000) {  // sweeps by itself until the divider is dragged
            const double t = std::fmod(in.ms / 1000.0, 7.0) / 7.0;
            split_ = float(0.5 + 0.36 * std::sin(t * 6.283185307));
          }
          p.tex2 = 1, p.split = split_;
          f.shapes.push_back(p);
          const float dx = std::floor(pic.x + split_ * pic.w);
          f.shapes.push_back(Fill({dx - 1, pic.y, 2, pic.h}, 1, 0xF0E8DCC0));
          f.shapes.push_back(Icon("scroll_thumb", {dx - 12, pic.y + pic.h / 2 - 10, 24, 20}));
          for (int sideno = 0; sideno < 2; ++sideno) {
            const char* t = sideno ? Tx(T::panel_with_mod) : Tx(T::panel_before);
            const float w = Approx(t, 13) + 20;
            const Rect lr{sideno ? pic.Right() - w - 10 : pic.x + 10, pic.y + 10, w, 22};
            f.shapes.push_back(Fill(lr, 11, 0xA0000000));
            text('M', lr, kIvory, t);
          }
          hit("split", pic);
        } else {
          f.shapes.push_back(p);
        }
      } else {
        text('M', pic, kDim, in.media_missing ? Tx(T::panel_no_preview) : Tx(T::panel_loading_preview));
      }
      y = frame.Bottom() + 12;
    }
    text('T', {right.x + 4, y, right.w - 8, 28}, kGold, feat.title);
    y += 30;
    if (feat.is_preset) {
      bool any = false;  // which preset is in use, or none
      for (const FeatureView& fv : pg.features) any |= fv.is_preset && preset_on(fv);
      if (!any) text('L', {right.x + 4, y, right.w - 8, 18}, kOrange, Tx(T::preset_custom));
    } else if (feat.has_switch) {
      text('L', {right.x + 4, y, right.w - 8, 18}, kDim,
           v.live(feat.id) ? Tx(T::panel_live) : Tx(T::panel_next_start));
    }
    y += 22;
    if (const Blocker block = feat.is_preset ? Blocker{} : blocked(feat.id); !block.id.empty()) {
      text('L', {right.x + 4, y, right.w - 8, 18}, kOrange, block.text + ".");
      y += 22;
    }
    if (!v.need_met(feat.need)) {
      text('L', {right.x + 4, y, right.w - 8, 54}, kOrange, NeedNote(feat.need));
      y += 58;
    }
    if (foe::HasTable(feat.id)) {  // who carries what: the chances as the slider stands (also while it is dragged)
      const bool off = get(feat.id) == 0;
      int scale = get(foe::kKeyChance);
      if (drag_value_ >= 0 && drag_.rfind("sld:", 0) == 0) {
        const size_t k = size_t(std::atoi(drag_.c_str() + 4));
        if (k < feat.rows.size() && feat.rows[k].id == foe::kKeyChance) scale = int(drag_value_);
      }
      const float lh = std::clamp(std::floor((right.Bottom() - y - 110) / float(foe::kTableRows + 1)), 14.0f, 19.0f);
      const float cw = std::clamp(std::floor(right.w * 0.095f), 38.0f, 58.0f), x0 = right.Right() - 10 - foe::kBands * cw;
      const Rect box{right.x, y, right.w, lh * (foe::kTableRows + 1) + 14};
      f.shapes.push_back(Sprite("stone", box, 0.4f, Grey(0.7f)));
      float ty = y + 7;
      text('L', {right.x + 12, ty, x0 - right.x - 14, lh}, kDim, Tx(T::foe_table_head));
      for (int b = 0; b < foe::kBands; ++b) text('M', {x0 + b * cw, ty, cw, lh}, off ? kOffText : kGold, foe::BandText(b));
      for (int i = 0; i < foe::kTableRows; ++i) {
        ty += lh;
        const foe::TableRow row = foe::TableRowAt(i, scale);
        if (row.head) {
          text('L', {right.x + 12, ty, right.w - 24, lh}, off ? kOffText : kGold, row.text);
          continue;
        }
        text('L', {right.x + 18, ty, x0 - right.x - 20, lh}, off ? kOffText : kTan, row.text);
        for (int b = 0; b < foe::kBands; ++b)
          text('M', {x0 + b * cw, ty, cw, lh}, off ? kOffText : (row.cell[b] == "-" ? kDim : kIvory), row.cell[b]);
      }
      y = box.Bottom() + 8;
    }
    const Rect details{right.x, y, right.w, right.Bottom() - y};
    // the bezel is a hollow frame: stone under it
    f.shapes.push_back(Sprite("stone", {details.x + 6, details.y + 6, details.w - 12, details.h - 12}, 0.4f, Grey(0.85f)));
    f.shapes.push_back(Sprite("bezel", details, 0.6f));
    text('B', {details.x + 16, details.y + 12, details.w - 30, details.h - 22}, kTan, DetailsText(feat.blurb, feat.details));
    f.details_hover = details.Has(in.mx, in.my);
  }

  // ---- buttons ----
  {
    const float by = foot.y + (foot.h - 40) / 2 + 2;
    button("window", {foot.x + 26, by, 200, 40}, Tx(T::panel_options_window));
    const bool armed = in.ms - reset_armed_ms_ < 4000;
    button("reset", {foot.x + 236, by, 200, 40}, armed ? Tx(T::panel_reset_sure) : Tx(T::panel_reset));
    button("done", {foot.Right() - 26 - 160, by, 160, 40}, Tx(T::panel_done));
    text('M', {foot.x + 450, by, foot.w - 450 - 200, 40}, kTan, Tx(T::panel_star_note));
  }
  return f;
}

}  // namespace pstf::options
