// SPDX-License-Identifier: GPL-2.0-or-later
// The in-game options window (pure). Layout: a panel over a dimmed screen. Header (the Z medallion, title, restart
// notice), the page list on the left, the page's feature cards in the middle (the selected card opens to show its
// parts: switches and sliders), the selected feature on the right (its preview video or before/after picture, what
// it does, details), buttons at the bottom. Every piece is the game's own UI art (tools/make_options_ui.py: its
// stone boxes, ribbed band, NORMBUTT buttons, gem checkboxes, crystal slider, scroll arrows), drawn as 9-slices so
// it scales to any UI size; text is the game's fonts on engine labels.
// This file decides the layout, the mouse (hover, click, drag, wheel) and what a frame shows. No engine, no files.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "core/ini_doc.h"
#include "core/options_catalog.h"
#include "core/rec_changes.h"
#include "modules/options/options_logic.h"

namespace pstf::options {

struct Rect {
  float x = 0, y = 0, w = 0, h = 0;
  bool Has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
  float Right() const { return x + w; }
  float Bottom() const { return y + h; }
};

struct FeatureView {
  std::string id;  // ini id of its switch, or of its number (a feature that is only a number)
  std::string title, blurb, details, media;  // details: the catalog's ("" = the blurb alone)
  Preview preview = Preview::None;
  Need need = Need::None;
  Badge badge = Badge::Optional;
  bool has_switch = false;
  std::vector<OptRow> rows;  // its sub switches and numbers
  // A preset card (Start page, core/presets.h): its gem is lit while every key has the preset's value, and a click
  // sets them all. The keys can still be changed one by one afterwards.
  bool is_preset = false;
  std::vector<std::pair<std::string, int>> preset;
};

struct PageView {
  std::string id, title, blurb;
  std::vector<FeatureView> features;
};

// Catalog features whose switch (or number) the shipped ini has; Baldur.lua rows and actions stay in the options
// window. The Start page holds the presets (core/presets.h).
std::vector<PageView> BuildPages(const std::vector<IniEntry>& entries);

struct Values {
  std::function<int(const std::string&)> get;       // the value on disk
  std::function<bool(const std::string&)> live;     // applies at once
  std::function<bool(const std::string&)> pending;  // saved, waits for a restart
  std::function<bool(Need)> need_met;
  std::function<int(const std::string&)> def;       // the shipped default
  std::vector<RecOffer> offers;                     // changed recommendations: the first one shows under the header
};

struct Input {
  float sw = 1366, sh = 768;  // UI size
  float mx = -1, my = -1;     // mouse, UI px
  bool held = false;          // left button down now
  int wheel = 0;              // notches since the last frame, + = up
  double ms = 0;
  bool media_ready = false, media_missing = false;
};

// Something to draw: an atlas piece (sprite >= 0, an index into kAtlas) or a flat shape / picture.
struct Shape {
  Rect r;
  int sprite = -1;
  uint32_t tint = 0xFFFFFFFF;  // sprites: multiplies the art
  float k = 0.5f;              // sprites: UI px per atlas px for the slice insets
  bool tile = true;
  // flat shapes and pictures
  float radius = 0;
  uint32_t top = 0, bottom = 0, border = 0;
  float border_w = 0;
  uint32_t glow = 0;
  float glow_w = 0, shadow = 0, shadow_a = 0.5f, grain = 0;
  int tex = -1, tex2 = -1;  // 0 the preview (video, still or "before"), 1 "after"
  float split = -1, alpha = 1;
};

// An engine label. Group = its style in the menu: H title, T feature title, N page list, C card title, L/R/M small
// text left/right/centred, K button text, P badge text, B the scrolling details text.
struct Text {
  char group = 'L';
  Rect r;
  uint32_t bgr = 0;  // the engine's text colour (0xBBGGRR)
  std::string text;
};

struct Action {
  enum Kind { Set, Close, Window, Sound, UseRec, KeepRec, Preset } kind = Set;  // Preset: id picked, value = keys it changes (its Sets follow)
  std::string id;
  int value = 0;
};

struct PreviewWant {
  std::string still, after, video;  // file names in config_media
  Rect r;
};

struct Frame {
  std::vector<Shape> shapes;
  std::vector<Text> texts;
  std::vector<Action> actions;
  PreviewWant preview;
  bool details_hover = false;
  int dropped = 0;  // texts with no free slot (a test fails on any)
  float scale = 1;
};

int SlotCount(char group);
int SpriteIndex(const char* name);  // kAtlas index, -1 unknown

class View {
 public:
  explicit View(std::vector<PageView> pages) : pages_(std::move(pages)) {}
  Frame Build(const Input& in, const Values& v);
  void Open(int page);
  int Page() const { return page_; }
  int Selected() const { return sel_; }
  const std::vector<PageView>& Pages() const { return pages_; }
  int PageOf(const std::string& id) const;
  Rect HitRect(const std::string& id) const;  // a click target of the last frame (w 0 = none)

 private:
  struct Hit {
    std::string id;
    Rect r;
  };
  std::vector<PageView> pages_;
  int page_ = 0, sel_ = 0, scroll_ = 0;
  bool was_held_ = false;
  std::string press_, drag_;
  float drag_value_ = -1, split_ = 0.5f;
  double touched_ms_ = -1e9, reset_armed_ms_ = -1e9;
  std::vector<Hit> hits_;
};

}  // namespace pstf::options
