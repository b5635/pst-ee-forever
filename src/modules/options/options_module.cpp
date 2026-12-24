// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/options/options_module.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <climits>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "core/ini_doc.h"
#include "core/install_check.h"
#include "core/media_reader.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/rec_changes.h"
#include "core/tick.h"
#include "engine/game_options.h"
#include "engine/input.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "engine/ui_draw.h"
#include "modules/dev/lua_bridge.h"
#include "modules/options/options_logic.h"
#include "modules/options/options_menu.h"
#include "modules/options/options_view.h"
#include "modules/options/ui_atlas.h"

namespace pstf::options {
namespace {

struct State {
  bool on = false;
  std::vector<OptPage> pages;
  IniMap run;   // what the game runs with: the start values, then every live change
  IniMap disk;  // pst_forever.ini as last read or written
  int saves = 0, live = 0, restart = 0;
  std::vector<IniEntry> entries;  // the shipped ini
  std::vector<RecOffer> offers;   // changed recommendations not answered yet
} g;

std::string Value(const IniMap& m, const std::string& id) {
  const auto it = m.find(id);
  return it == m.end() ? std::string() : it->second;
}

bool Pending(const std::string& id) {
  const std::string d = Value(g.disk, id);
  return !d.empty() && d != Value(g.run, id);
}

// The answers to changed recommendations, in the options window's own file: answered in one window counts in both.
std::string ToolIni() { return std::string(DataDir()) + "\\config_tool.ini"; }
std::string ToolGet(const char* key) {
  char buf[2048];
  GetPrivateProfileStringA("ui", key, "", buf, sizeof buf, ToolIni().c_str());
  return buf;
}
void ToolAdd(const char* key, const std::string& mark) {
  const std::string was = ToolGet(key), now = AddAnswer(was, mark);
  if (now != was && !WritePrivateProfileStringA("ui", key, now.c_str(), ToolIni().c_str()))
    Log("options: config_tool.ini not written, %s is asked again", mark.c_str());
}
void RefreshOffers() {
  g.offers = RecOffers(RecChanges(), g.entries, [](const std::string& id) { return Value(g.disk, id); }, ToolGet("rec_answered"));
}

bool IsShippedKey(const std::string& id) {
  for (const IniEntry& e : g.entries)
    if (e.Id() == id) return true;
  return false;
}

int PendingCount() {
  int n = 0;
  for (const auto& [id, v] : g.disk)
    if (Pending(id)) ++n;
  return n;
}

// The Baldur.lua switches as the running game has them (their CInfGame fields), into both maps: they never wait
// for a restart. Called whenever the ini is read again (ConfigOnDisk knows only pst_forever.ini).
void SyncLua() {
  for (const std::string& id : PanelLuaKeys()) {
    int v = 0;
    if (engine::GetGameOption(id, &v)) g.disk[id] = g.run[id] = std::to_string(v != 0 ? 1 : 0);
  }
}

void LiveLua(std::string_view id, int v) { engine::SetGameOption(id, v != 0 ? 1 : 0); }

// Saves and, for a live key, applies. 1 = applied now, 2 = saved for the next start, 0 = not saved.
int Set(const OptRow& r, int v) {
  v = r.num ? std::max(r.lo, std::min(r.hi, v)) : (v != 0 ? 1 : 0);
  const std::string text = std::to_string(v);
  if (IsPanelLuaKey(r.id)) {  // Baldur.lua: the engine's field now, its own file when the game closes
    if (!engine::SetGameOption(r.id, v)) {
      Log("options: %s = %d not set: no game to set it in", r.id.c_str(), v);
      return 0;
    }
    ++g.saves, ++g.live;
    g.disk[r.id] = g.run[r.id] = text;
    Log("options: %s = %d, applied now (Baldur.lua)", r.id.c_str(), v);
    return 1;
  }
  if (!SaveConfigValue(r.id, text)) return 0;
  ToolAdd("rec_answered", MarkFor(RecChanges(), g.entries, r.id));  // the player's own pick is an answer too
  ++g.saves;
  g.disk[r.id] = text;
  if (ApplyLive(r.id, v)) {
    g.run[r.id] = text;
    ++g.live;
    Log("options: %s = %d, applied now", r.id.c_str(), v);
    return 1;
  }
  ++g.restart;
  Log("options: %s = %d, saved; it takes effect at the next start (%s)", r.id.c_str(), v,
      Pending(r.id) ? "differs from what runs now" : "same as what runs now");
  return 2;
}

const OptRow* Row(engine::LuaState* L) {
  const std::string id = engine::LuaStringArg(L, 1);
  const OptRow* r = FindRow(g.pages, id);
  if (!r) Log("options: no row %s", id.c_str());
  return r;
}

// PSTF_OptReload() -> keys waiting for a restart. Reads the ini again (the options window may have changed it):
// a live key that changed there applies now.
int __cdecl LuaReload(engine::LuaState* L) {
  g.disk = ConfigOnDisk();
  SyncLua();
  int applied = 0;
  for (const OptPage& p : g.pages)
    for (const OptRow& r : p.rows) {
      const std::string d = Value(g.disk, r.id);
      if (d.empty() || d == Value(g.run, r.id) || !IsLive(r.id)) continue;
      IniMap one{{"v", d}};
      if (ApplyLive(r.id, IniInt(one, "v", 0))) g.run[r.id] = d, ++applied;
    }
  const int n = PendingCount();
  Log("options: panel opened, %d key(s) wait for a restart%s", n,
      applied ? (", " + std::to_string(applied) + " changed in the options window applied now").c_str() : "");
  engine::LuaPushNumber(L, n);
  return 1;
}

// PSTF_OptGet(id) -> value on disk, live (1/0), waits for a restart (1/0).
int __cdecl LuaGet(engine::LuaState* L) {
  const OptRow* r = Row(L);
  if (r && IsPanelLuaKey(r->id)) SyncLua();
  const std::string v = r ? Value(g.disk, r->id) : std::string();
  engine::LuaPushString(L, v.c_str());
  engine::LuaPushNumber(L, r && IsLive(r->id) ? 1 : 0);
  engine::LuaPushNumber(L, r && Pending(r->id) ? 1 : 0);
  return 3;
}

// PSTF_OptSet(id, value) -> 1 applied now, 2 saved for the next start, 0 failed.
int __cdecl LuaSet(engine::LuaState* L) {
  const OptRow* r = Row(L);
  engine::LuaPushNumber(L, r ? Set(*r, int(engine::LuaNumberArg(L, 2, 0))) : 0);
  return 1;
}

// PSTF_OptStep(id, dir) -> new value, status (as PSTF_OptSet). A number row one step up or down.
int __cdecl LuaStep(engine::LuaState* L) {
  const OptRow* r = Row(L);
  if (!r || !r->num) {
    engine::LuaPushNumber(L, 0);
    engine::LuaPushNumber(L, 0);
    return 2;
  }
  IniMap one{{"v", Value(g.disk, r->id)}};
  const int cur = IniInt(one, "v", r->lo);
  const int next = StepValue(cur, r->lo, r->hi, r->step, int(engine::LuaNumberArg(L, 2, 0)));
  const int st = next == cur ? 1 : Set(*r, next);
  engine::LuaPushNumber(L, next);
  engine::LuaPushNumber(L, st);
  return 2;
}

// PSTF_OptFormat(id, value) -> "40%", "450 px", "your display".
int __cdecl LuaFormat(engine::LuaState* L) {
  const OptRow* r = Row(L);
  const std::string s = FormatValue(int(engine::LuaNumberArg(L, 2, 0)), r ? r->unit : "");
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// PSTF_OptPending() -> keys saved that wait for a restart.
int __cdecl LuaPending(engine::LuaState* L) {
  engine::LuaPushNumber(L, PendingCount());
  return 1;
}

// PSTF_OptState() -> "rows live saves applied restart pending": the probe for tests.
int __cdecl LuaState(engine::LuaState* L) {
  size_t rows = 0, live = 0;
  for (const OptPage& p : g.pages)
    for (const OptRow& r : p.rows) ++rows, live += IsLive(r.id) ? 1 : 0;
  char b[128];
  std::snprintf(b, sizeof b, "%zu %zu %d %d %d %d", rows, live, g.saves, g.live, g.restart, PendingCount());
  Log("lua: PSTF_OptState -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// PSTF_OptRows([live_only]) -> "id:num:lo:hi:live;..." every row the panel shows (the audit test walks it).
int __cdecl LuaRows(engine::LuaState* L) {
  const bool live_only = engine::LuaNumberArg(L, 1, 0) != 0;
  std::string out;
  std::set<std::string> seen;
  for (const OptPage& p : g.pages)
    for (const OptRow& r : p.rows) {
      if (!seen.insert(r.id).second || (live_only && !IsLive(r.id))) continue;
      out += r.id + ":" + (r.num ? "1" : "0") + ":" + std::to_string(r.lo) + ":" + std::to_string(r.hi) + ":" +
             (IsLive(r.id) ? "1" : "0") + ";";
    }
  engine::LuaPushString(L, out.c_str());
  return 1;
}

// PSTF_OptWindow() -> 1 if pst_forever_config.exe started (the full options window, every key).
int __cdecl LuaWindow(engine::LuaState* L) {
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring dir(exe);
  dir = dir.substr(0, dir.find_last_of(L"\\/"));
  const std::wstring tool = dir + L"\\pst_forever_config.exe";
  const auto r = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", tool.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL));
  Log("options: options window %s", r > 32 ? "started" : "could not start (pst_forever_config.exe missing?)");
  engine::LuaPushNumber(L, r > 32 ? 1 : 0);
  return 1;
}

std::string Transform(const std::string& ui) {
  std::string out = AddStartRow(AddEscButton(ui));
  const bool esc = out.find("PSTF_OPTIONS_BUTTON\"\n\t\tenabled") != std::string::npos;
  const bool start = out.find("menu = \"PSTF_OPTIONS\"") != std::string::npos;
  Log("options: button on the options screen %s, row in the main menu's Options %s", esc ? "added" : "NOT added (menu differs)",
      start ? "added" : "NOT added (menu differs)");
  return out;
}


// ---- the window (options_view.h): the brown layout, the game's own UI art (data/ui/options_ui.png) ----

struct Win {
  std::unique_ptr<View> view;
  std::vector<IniEntry> entries;
  std::map<std::string, int> defaults;
  bool open = false, watching = false, held = false;
  int wheel = 0;
  Frame last;
  std::string last_records;
  bool need[8] = {true, true, true, true, true, true, true, true};
  bool atlas_tried = false, atlas_ok = false;
  // preview
  std::string want_key;
  std::unique_ptr<media::VideoStream> video;
  uint64_t serial = 0;
  bool ready = false, missing = false;
  media::Image frame;
  uint64_t frames_drawn = 0, uploads = 0;
} w;

constexpr int kSlotPreview = 0, kSlotAfter = 1, kSlotAtlas = 2;

std::wstring GameDir() {
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring dir(exe);
  return dir.substr(0, dir.find_last_of(L"\\/"));
}

size_t CountFiles(const std::wstring& pattern, size_t cap) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return 0;
  size_t n = 0;
  do {
    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) ++n;
  } while (n < cap && FindNextFileW(h, &fd));
  FindClose(h);
  return n;
}

void ProbeNeeds() {
  const std::wstring g = GameDir(), hd = g + L"\\pst_forever\\assets\\hires";
  w.need[int(Need::Voice)] = CountFiles(g + L"\\override\\VT*.WAV", 5) > 0;
  w.need[int(Need::HdAreas)] = CountFiles(hd + L"\\*.TIS", 2) > 0;
  w.need[int(Need::HdSprites)] = CountFiles(hd + L"\\sprites\\*.HDS", 2) > 0;
  w.need[int(Need::HdEffects)] = CountFiles(hd + L"\\effects\\*.HDS", 2) > 0;
  w.need[int(Need::HdAnims)] = CountFiles(hd + L"\\anims\\*.HDS", 2) > 0;
  w.need[int(Need::HdPortraits)] = CountFiles(hd + L"\\portraits\\*", 2) > 0;
  w.need[int(Need::LightingData)] = CountBakedAreas(g + L"\\pst_forever\\assets\\lighting") > 0;
}

void OnMouse(const engine::MouseEvent& e) {
  if (!w.open) return;
  if (e.kind == 1 && e.button == 1) w.held = true;
  else if (e.kind == 2 && e.button == 1) w.held = false;
  else if (e.kind == 3) w.wheel += e.dy;
}

Values MakeValues() {
  Values v;
  v.get = [](const std::string& id) {
    IniMap one{{"v", Value(g.disk, id)}};
    return IniInt(one, "v", 0);
  };
  v.live = [](const std::string& id) { return IsLive(id); };
  v.pending = [](const std::string& id) { return Pending(id); };
  v.need_met = [](Need n) { return int(n) < 8 ? w.need[int(n)] : true; };
  v.def = [](const std::string& id) {
    const auto it = w.defaults.find(id);
    return it == w.defaults.end() ? 0 : it->second;
  };
  v.offers = g.offers;
  return v;
}

std::wstring MediaPath(const std::string& name) {
  return GameDir() + L"\\pst_forever\\config_media\\" + std::wstring(name.begin(), name.end());
}

// The preview the frame asks for: a new one stops the old video and loads the new pictures.
void SyncPreview(const PreviewWant& p) {
  const std::string key = p.video + "|" + p.still + "|" + p.after;
  if (key == w.want_key) return;
  w.want_key = key;
  w.video.reset();
  w.serial = 0;
  w.ready = false, w.missing = false;
  if (!p.video.empty()) {
    w.video = std::make_unique<media::VideoStream>();
    if (!w.video->Open(MediaPath(p.video))) w.video.reset(), w.missing = true;
    Log("options: preview %s %s", p.video.c_str(), w.video ? "playing" : "missing");
  } else if (!p.still.empty()) {
    media::Image a, b;
    const bool ok_a = media::LoadImageFile(MediaPath(p.still), &a);
    const bool ok_b = p.after.empty() || media::LoadImageFile(MediaPath(p.after), &b);
    if (ok_a && ok_b) {
      engine::UiTexture(kSlotPreview, a.rgba.data(), a.w, a.h);
      if (!p.after.empty()) engine::UiTexture(kSlotAfter, b.rgba.data(), b.w, b.h);
      w.ready = true;
      ++w.uploads;
    } else {
      w.missing = true;
    }
    Log("options: preview %s%s%s %s", p.still.c_str(), p.after.empty() ? "" : " + ", p.after.c_str(),
        w.ready ? "shown" : "missing");
  }
}

void DoClose() {
  w.open = false;
  w.video.reset();
  w.want_key.clear();
  w.ready = false;
}

// PSTF_OptOpen([page]) -> 1. The window opens where it was left (or on the page with that id).
int __cdecl LuaOpen(engine::LuaState* L) {
  if (!w.watching) {
    w.watching = engine::WatchMouse(&OnMouse);
    if (!w.watching) Log("options: SDL_AddEventWatch differs from the manifest: no mouse in the options window");
  }
  g.disk = ConfigOnDisk();
  SyncLua();
  for (const OptPage& p : g.pages)
    for (const OptRow& r : p.rows) {
      const std::string d = Value(g.disk, r.id);
      if (d.empty() || d == Value(g.run, r.id) || !IsLive(r.id)) continue;
      IniMap one{{"v", d}};
      if (ApplyLive(r.id, IniInt(one, "v", 0))) g.run[r.id] = d;
    }
  RefreshOffers();
  for (const RecOffer& o : g.offers) Log("options: changed recommendation offered: %s", o.head.c_str());
  ProbeNeeds();
  const std::string page = engine::LuaStringArg(L, 1);
  w.view->Open(page.empty() ? w.view->Page() : std::max(0, w.view->PageOf(page)));
  w.open = true;
  w.held = false, w.wheel = 0;
  w.last_records.clear();
  Log("options: window opened on %s, %d key(s) wait for a restart", w.view->Pages()[w.view->Page()].title.c_str(),
      PendingCount());
  engine::LuaPushNumber(L, 1);
  return 1;
}

int __cdecl LuaClose(engine::LuaState*) {
  if (w.open) Log("options: window closed");
  DoClose();
  return 0;
}

// PSTF_OptFrame(sw, sh) -> records ("" = as last frame), commands ("close;snd:RES;"). One per drawn frame.
int __cdecl LuaFrame(engine::LuaState* L) {
  Input in;
  in.sw = float(engine::LuaNumberArg(L, 1, 1366));
  in.sh = float(engine::LuaNumberArg(L, 2, 768));
  int mx = -1, my = -1;
  engine::MouseUi(&mx, &my);
  in.mx = float(mx), in.my = float(my);
  in.held = w.held;
  in.wheel = w.wheel;
  w.wheel = 0;
  in.ms = double(GetTickCount64());
  in.media_ready = w.ready;
  in.media_missing = w.missing;
  w.last = w.view->Build(in, MakeValues());
  std::string cmd;
  bool refresh = false;
  for (const Action& a : w.last.actions) {
    if (a.kind == Action::Set) {
      if (const OptRow* r = FindRow(g.pages, a.id)) {
        Set(*r, a.value);
      } else if (IsShippedKey(a.id)) {  // a preset sets keys the window has no row for (Advanced rows)
        OptRow r;
        r.id = a.id, r.num = true, r.lo = INT_MIN, r.hi = INT_MAX;
        Set(r, a.value);
      } else {
        Log("options: %s is not a row of the window", a.id.c_str());
      }
      refresh = true;  // once after all of them: a preset sets a hundred keys in one frame
    } else if (a.kind == Action::Preset) {
      Log("options: preset %s picked: %d setting(s) change", a.id.c_str(), a.value);
    } else if (a.kind == Action::UseRec || a.kind == Action::KeepRec) {
      for (const RecOffer& o : std::vector<RecOffer>(g.offers)) {
        if (o.id != a.id) continue;
        if (a.kind == Action::UseRec) {
          IniMap one{{"v", o.value}};
          OptRow r;  // it may be a setting this window has no row for
          r.id = o.id, r.num = true, r.lo = INT_MIN, r.hi = INT_MAX;
          Set(r, IniInt(one, "v", 0));
        } else {
          ToolAdd("rec_answered", o.mark);
          Log("options: changed recommendation for %s dismissed", o.id.c_str());
        }
      }
      RefreshOffers();
    } else if (a.kind == Action::Sound) {
      cmd += "snd:" + a.id + ";";
    } else if (a.kind == Action::Close) {
      cmd += "close;";
    } else if (a.kind == Action::Window) {
      const std::wstring dir = GameDir(), tool = dir + L"\\pst_forever_config.exe";
      const auto r = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", tool.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL));
      Log("options: options window %s", r > 32 ? "started" : "could not start (pst_forever_config.exe missing?)");
    }
  }
  if (refresh) RefreshOffers();
  if (w.last.dropped) Log("options: %d text(s) found no label slot", w.last.dropped);
  SyncPreview(w.last.preview);
  std::string rec;
  std::map<char, int> n;
  char num[96];
  for (const Text& t : w.last.texts) {
    std::snprintf(num, sizeof num, "%c%d\x1f%d\x1f%d\x1f%d\x1f%d\x1f%u\x1f", t.group, ++n[t.group], int(t.r.x), int(t.r.y),
                  int(t.r.w), int(t.r.h), unsigned(t.bgr));
    rec += num + t.text + "\x1e";
  }
  if (rec == w.last_records) {
    rec.clear();
  } else {
    w.last_records = rec;
    if (rec.empty()) rec = "\x1e";
  }
  engine::LuaPushString(L, rec.c_str());
  engine::LuaPushString(L, cmd.c_str());
  return 2;
}

bool LoadAtlas() {
  if (w.atlas_tried) return w.atlas_ok;
  w.atlas_tried = true;
  media::Image a;
  const std::wstring path = GameDir() + L"\\pst_forever\\assets\\ui\\options_ui.png";
  const bool read = media::LoadImageFile(path, &a, true) && a.w == kAtlasW && a.h == kAtlasH;
  size_t clear = 0;  // see-through texels: none = the alpha was lost on the way (every piece gets a black box)
  for (size_t i = 3; read && i < a.rgba.size(); i += 4) clear += a.rgba[i] == 0 ? 1 : 0;
  w.atlas_ok = read && clear > 0 && engine::UiTexture(kSlotAtlas, a.rgba.data(), a.w, a.h, false);
  Log("options: art %s (%zu see-through texels)",
      w.atlas_ok ? "loaded (assets\\ui\\options_ui.png)" : "missing, not this build's or with no alpha: plain shapes", clear);
  return w.atlas_ok;
}

// PSTF_OptDraw(sw, sh) -> 0 (the chrome item's frame): the art and the preview of the last PSTF_OptFrame.
int __cdecl LuaDraw(engine::LuaState* L) {
  const float sw = float(engine::LuaNumberArg(L, 1, 1366)), sh = float(engine::LuaNumberArg(L, 2, 768));
  if (w.open && engine::UiDrawBegin(sw, sh)) {
    const bool art = LoadAtlas();
    if (w.video && w.video->Latest(&w.frame, &w.serial)) {
      engine::UiTexture(kSlotPreview, w.frame.rgba.data(), w.frame.w, w.frame.h);
      w.ready = true;
      ++w.uploads;
    }
    if (w.video && w.video->Failed() && !w.ready) w.missing = true;
    for (const Shape& s : w.last.shapes) {
      if (s.sprite >= 0) {
        const AtlasSprite& a = kAtlas[s.sprite];
        if (art) {
          engine::UiSprite u;
          u.x = s.r.x, u.y = s.r.y, u.w = s.r.w, u.h = s.r.h, u.slot = kSlotAtlas;
          u.sx = float(a.x), u.sy = float(a.y), u.sw = float(a.w), u.sh = float(a.h);
          u.l = float(a.l), u.t = float(a.t), u.r = float(a.r), u.b = float(a.b), u.k = s.k, u.tint = s.tint, u.tile = s.tile;
          engine::UiDrawSprite(u);
        } else {  // no art file: a plain dark box in its place
          engine::UiShape u;
          u.x = s.r.x, u.y = s.r.y, u.w = s.r.w, u.h = s.r.h, u.radius = 6, u.top = 0xFF2A1F16, u.bottom = 0xFF1A130D;
          u.border = 0xFF7A4A2A, u.border_w = 1;
          engine::UiDraw(u);
        }
        continue;
      }
      engine::UiShape u;
      u.x = s.r.x, u.y = s.r.y, u.w = s.r.w, u.h = s.r.h, u.radius = s.radius;
      u.top = s.top, u.bottom = s.bottom, u.border = s.border, u.border_w = s.border_w;
      u.glow = s.glow, u.glow_w = s.glow_w, u.shadow = s.shadow, u.shadow_a = s.shadow_a, u.grain = s.grain;
      u.tex = s.tex, u.tex2 = s.tex2, u.split = s.split, u.alpha = s.alpha;
      engine::UiDraw(u);
    }
    engine::UiDrawEnd();
    ++w.frames_drawn;
  }
  engine::LuaPushNumber(L, 0);
  return 1;
}

// Probe: PSTF_OptWin() -> "open page selected shapes texts frames uploads preview_ready art ui_draw_stats".
int __cdecl LuaWin(engine::LuaState* L) {
  char b[256];
  std::snprintf(b, sizeof b, "%d %s %d %zu %zu %llu %llu %d %d %s", w.open ? 1 : 0,
                w.view->Pages()[w.view->Page()].id.c_str(), w.view->Selected(), w.last.shapes.size(),
                w.last.texts.size(), static_cast<unsigned long long>(w.frames_drawn),
                static_cast<unsigned long long>(w.uploads), w.ready ? 1 : 0, w.atlas_ok ? 1 : 0,
                engine::UiDrawStats().c_str());
  Log("lua: PSTF_OptWin -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// Probe: PSTF_RecAnswers([answered, told]) -> offers open now, the answered and told lists of config_tool.ini. With
// arguments the lists are set first ("" = nothing answered: the offers come back).
int __cdecl LuaRecAnswers(engine::LuaState* L) {
  const std::string a = engine::LuaStringArg(L, 1), t = engine::LuaStringArg(L, 2);
  if (engine::LuaTop(L) >= 2) {
    WritePrivateProfileStringA("ui", "rec_answered", a.c_str(), ToolIni().c_str());
    WritePrivateProfileStringA("ui", "rec_told", t.c_str(), ToolIni().c_str());
    RefreshOffers();
  }
  const std::string na = ToolGet("rec_answered"), nt = ToolGet("rec_told");
  Log("lua: PSTF_RecAnswers -> %zu offers, answered [%s], told [%s]", g.offers.size(), na.c_str(), nt.c_str());
  engine::LuaPushNumber(L, double(g.offers.size()));
  engine::LuaPushString(L, na.c_str());
  engine::LuaPushString(L, nt.c_str());
  return 3;
}

// Probe: PSTF_OptHit(id) -> x, y (UI px, the centre of that click target in the last frame; -1 none). id as the
// view's ("tog:3", "sld:0", "done") or by name: "nav:<page id>", "card:<ini id>", "tog:<ini id>".
int __cdecl LuaHit(engine::LuaState* L) {
  std::string id = engine::LuaStringArg(L, 1);
  const size_t c = id.find(':');
  if (c != std::string::npos && id.rfind("nav:", 0) != 0 && c + 1 < id.size() && (id[c + 1] < '0' || id[c + 1] > '9')) {
    // "tog:lighting.key_shadows", "tog:preset:vanilla": the card of that feature on the open page
    const auto& fs = w.view->Pages()[w.view->Page()].features;
    for (size_t i = 0; i < fs.size(); ++i)
      if (fs[i].id == id.substr(c + 1)) id = id.substr(0, c + 1) + std::to_string(i);
  } else if (id.rfind("nav:", 0) == 0 && !(id.size() > 4 && id[4] >= '0' && id[4] <= '9')) {
    id = "nav:" + std::to_string(w.view->PageOf(id.substr(4)));
  }
  const Rect r = w.view->HitRect(id);
  engine::LuaPushNumber(L, r.w > 0 ? std::floor(r.x + r.w / 2) : -1);
  engine::LuaPushNumber(L, r.w > 0 ? std::floor(r.y + r.h / 2) : -1);
  return 2;
}


// One line in the game's message log the first time a changed recommendation waits for an answer.
void TellTick(uint64_t) {
  static int frame = 0;
  static bool done = false;
  if (done || ++frame % 120 != 0) return;
  std::vector<std::string> fresh;
  const std::string told = ToolGet("rec_told");
  for (const RecOffer& o : g.offers)
    if (!HasAnswer(told, o.mark)) fresh.push_back(o.mark);
  if (fresh.empty()) {
    done = true;
    return;
  }
  const std::string err = engine::LuaDoString((
      std::string("if not (worldScreen and e:GetActiveEngine() == worldScreen) then error('not in the world', 0) end "
      "Infinity_DisplayString(") + engine::LuaQuote(Tx(T::change_told)) + ")").c_str());
  if (!err.empty()) return;  // the main menu, a load: later
  for (const std::string& m : fresh) ToolAdd("rec_told", m);
  Log("options: told the player about %zu changed recommendation(s)", fresh.size());
  done = true;
}

}  // namespace

bool OptionsInstalled() { return g.on; }

void InstallOptions(const IniMap& ini) {
  if (!IniBool(ini, "menu.ingame_options", false)) {
    Log("options: in-game options window disabled in ini");
    return;
  }
  const std::string tmpl = EmbeddedIni();
  w.entries = ParseIniEntries(tmpl);
  g.pages = OptionPages(w.entries);
  if (tmpl.empty() || g.pages.empty()) {
    Log("options: no embedded ini; no in-game options window");
    return;
  }
  if (!engine::LuaApiAvailable() || !engine::InstallMenuHook()) {
    Log("options: Lua/menu functions differ from the manifest; no in-game options window");
    return;
  }
  for (const IniEntry& e : w.entries) {
    IniMap one{{"v", e.value}};
    w.defaults[e.Id()] = IniInt(one, "v", 0);
  }
  w.view = std::make_unique<View>(BuildPages(w.entries));
  g.run = ini;
  g.disk = ini;
  for (const std::string& id : PanelLuaKeys()) RegisterLive(id.c_str(), &LiveLua);
  engine::AddMenuTransform(&Transform);
  engine::AddMenuText(OptionsWindowMenu());
  dev::AddLuaFunction("PSTF_OptReload", &LuaReload);
  dev::AddLuaFunction("PSTF_OptGet", &LuaGet);
  dev::AddLuaFunction("PSTF_OptSet", &LuaSet);
  dev::AddLuaFunction("PSTF_OptStep", &LuaStep);
  dev::AddLuaFunction("PSTF_OptFormat", &LuaFormat);
  dev::AddLuaFunction("PSTF_OptPending", &LuaPending);
  dev::AddLuaFunction("PSTF_OptState", &LuaState);
  dev::AddLuaFunction("PSTF_OptRows", &LuaRows);
  dev::AddLuaFunction("PSTF_OptWindow", &LuaWindow);
  dev::AddLuaFunction("PSTF_OptOpen", &LuaOpen);
  dev::AddLuaFunction("PSTF_OptClose", &LuaClose);
  dev::AddLuaFunction("PSTF_OptFrame", &LuaFrame);
  dev::AddLuaFunction("PSTF_OptDraw", &LuaDraw);
  dev::AddLuaFunction("PSTF_OptWin", &LuaWin);
  dev::AddLuaFunction("PSTF_OptHit", &LuaHit);
  dev::AddLuaFunction("PSTF_RecAnswers", &LuaRecAnswers);
  g.entries = w.entries;
  RefreshOffers();
  AddTickHandler(&TellTick, "changed recommendations");
  g.on = true;
  size_t rows = 0, live = 0;
  for (const OptPage& p : g.pages)
    for (const OptRow& r : p.rows) ++rows, live += IsLive(r.id) ? 1 : 0;
  Log("options: in-game options window on (%zu pages, %zu settings, %zu of them apply at once)",
      w.view->Pages().size(), rows, live);
}

}  // namespace pstf::options
