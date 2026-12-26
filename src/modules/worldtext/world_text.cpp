// SPDX-License-Identifier: GPL-2.0-or-later
// [text] world_size. The engine's floating world texts (CGameText: the description shown when an info point
// "?" is clicked, the script DisplayText messages, the pause notice, the floating combat texts) are drawn at
// the engine's world-text base size, 10 (fontGetDefaultSize always returns it; CVidFont::SetResRef only
// overrides it from options.Fonts, which the shipped game does not set), while the interface texts (the
// dialogues, the journal, the tooltips: GUI items) draw at base 14 (uiDrawTooltip hardcodes 14 * zoom/100).
// Both are scaled by the Font Size slider's zoom (the engine sets the world font's zoom from the same field
// in CGameText::SetText), so the two keep their 10/14 ratio at every slider position and never match: a
// player report, "the question-mark texts are always smaller than the dialog or journal texts".
// The detours on CGameText::SetText (the engine sets an existing text's string and size) and on
// CGameText::CGameText (the info point branch constructs a fresh text with the fetched string and never
// calls SetText: measured in game, the first "?" click shows the text yet SetText stays silent) rewrite the
// font's base size field: 14 with the switch on; with it off only a text still carrying our own 14 is put
// back to the engine's own size (a size from the game's font options is left alone), before the engine reads
// it for the string heights and positions (CGameText::Render takes the size live from the font). The switch
// is read on every call, so every text set or created from then on follows it (texts already on screen keep
// their size until the engine sets them again).
#include "modules/worldtext/world_text.h"

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "core/live_options.h"
#include "core/log.h"
#include "core/patch.h"
#include "engine/frame.h"
#include "engine/lua.h"
#include "engine/sprites.h"
#include "engine/symbols.h"
#include "modules/dev/lua_bridge.h"

namespace pstf::worldtext {
namespace {

using SetTextFn = int64_t(__fastcall*)(void* text, void* point, int width, int life, unsigned char kind,
                                        void* str, int flag);
// CGameText::CGameText (lin 266990, win 140215140), IDA's prototype: (CGameArea *, CPoint const &, int,
// int, uchar, CString const &, int, CGameObject *, bool, uint) after `this`.
using CtorFn = int64_t(__fastcall*)(void* text, void* area, void* point, int a4, int a5, unsigned char kind,
                                     void* str, int a7, void* owner, unsigned char flag, int color);

SetTextFn g_settext = nullptr;
CtorFn g_ctor = nullptr;
bool g_installed = false;
bool g_on = true;
int32_t g_engine_size = 0;  // the size the engine itself gives a world text (its font options' or the default
                            // 10): remembered the first time the ON path replaces a size that is not ours,
                            // and what the OFF path puts back on a text still carrying our own 14
int32_t g_last_size = 0;  // probe: the size field of the last world text the detours touched
int32_t g_last_zoom = 0;  // probe: the zoom the engine set on that font
std::string g_last_text;  // probe: its words (tokens already filled in)
int g_count = 0;          // probe: world texts (set or created) the detours have rewritten

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

int32_t* SizeField(void* text) {
  return reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(text) + sym::kOffCTextFontSize);
}

int32_t* ZoomField(void* text) {
  return reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(text) + sym::kOffCTextFontZoom);
}

// The size field to the interface size, or back to the engine's own, and the probe globals after it. On: the
// interface's 14, remembering the engine's own size the first time (so the OFF path can put it back). Off:
// only a text still carrying our own 14 is undone, to that remembered size; any other size is the engine's
// or the player's font options', and the OFF path must not overwrite it (all toggles off = vanilla).
void ForceSize(void* text) {
  int32_t* size = SizeField(text);
  if (g_on) {
    if (*size != sym::kGuiTextBaseSize) {
      if (!g_engine_size) g_engine_size = *size;
      Log("text: world text size %d -> %d (the interface size)", *size, sym::kGuiTextBaseSize);
      *size = sym::kGuiTextBaseSize;
    }
  } else if (*size == sym::kGuiTextBaseSize && g_engine_size) {
    Log("text: world text size %d -> %d (undoing the mod's own 14)", *size, g_engine_size);
    *size = g_engine_size;
  }
  g_last_size = *size;
  g_last_zoom = *ZoomField(text);
  ++g_count;
}

void NoteText(void* str) {  // a CString: one pointer to its characters
  const char* s = str ? *static_cast<const char* const*>(str) : nullptr;
  g_last_text = s ? std::string(s, ::strnlen(s, 200)) : "";
}

int64_t __fastcall TextSetText(void* text, void* point, int width, int life, unsigned char kind, void* str,
                                int flag) {
  if (g_installed && text) ForceSize(text), NoteText(str);
  const int64_t r = g_settext(text, point, width, life, kind, str, flag);
  if (g_installed && text) {  // the engine sets the zoom inside SetText: read it after
    g_last_size = *SizeField(text);
    g_last_zoom = *ZoomField(text);
  }
  return r;
}

int64_t __fastcall TextCtor(void* text, void* area, void* point, int a4, int a5, unsigned char kind,
                             void* str, int a7, void* owner, unsigned char flag, int color) {
  if (g_installed) NoteText(str);
  const int64_t r = g_ctor(text, area, point, a4, a5, kind, str, a7, owner, flag, color);
  if (g_installed && text) ForceSize(text);  // the constructor left the engine's own size on the font
  return r;
}

void LiveWorldText(std::string_view, int value) {
  const bool on = value != 0;
  if (on == g_on) return;
  g_on = on;
  Log("text: world text size %s (live): the texts set from now on", on ? "on, the interface size"
                                                                        : "off, the vanilla size");
}

// Probe: PSTF_WorldText() -> hook installed, switch on, the size field of the last world text the detours
// touched, the zoom the engine set on that font, how many texts (set or created) they rewrote, and the
// words of the last one.
int __cdecl LuaWorldText(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_installed ? 1 : 0);
  engine::LuaPushNumber(L, g_on ? 1 : 0);
  engine::LuaPushNumber(L, g_last_size);
  engine::LuaPushNumber(L, g_last_zoom);
  engine::LuaPushNumber(L, g_count);
  engine::LuaPushString(L, g_last_text.c_str());
  return 6;
}

// Probe: PSTF_NearestTrigger() -> the info point ("?" description) closest to the party's first member: id,
// x, y, -1 when the world is not up or the area has none (then the closest in any area). Tests and staging
// of examine clicks use it.
int __cdecl LuaNearestTrigger(engine::LuaState* L) {
  int32_t id = -1, x = -1, y = -1;
  const std::vector<int32_t> party = engine::PartyIds();
  int px = 0, py = 0;
  uint64_t parea = 0;
  bool have_party = false;
  for (const int32_t p : party) {
    if (p <= 0) continue;
    engine::SpriteInfo s;
    if (engine::InterpDrawPos(p, &px, &py) && engine::GetSprite(p, &s)) {
      have_party = true;
      parea = s.area;
      break;
    }
  }
  int64_t best_same = std::numeric_limits<int64_t>::max();
  int32_t best_id = -1, best_x = -1, best_y = -1;
  for (const auto& o : engine::AllObjects()) {
    if (o.type != sym::kObjTypeTrigger) continue;
    if (engine::ObjectStrRef(o.id) == -1) continue;  // a switch or a trap, not an info point
    const int dx = o.x - px, dy = o.y - py;
    const int64_t d = static_cast<int64_t>(dx) * dx + static_cast<int64_t>(dy) * dy;
    if (have_party && o.area != parea) continue;
    if (d < best_same) {
      best_same = d;
      best_id = o.id;
      best_x = o.x;
      best_y = o.y;
    }
  }
  if (best_id < 0 && have_party) {  // no info point in the party's area: take the closest anywhere
    for (const auto& o : engine::AllObjects()) {
      if (o.type != sym::kObjTypeTrigger) continue;
      if (engine::ObjectStrRef(o.id) == -1) continue;
      const int dx = o.x - px, dy = o.y - py;
      const int64_t d = static_cast<int64_t>(dx) * dx + static_cast<int64_t>(dy) * dy;
      if (d < best_same) {
        best_same = d;
        best_id = o.id;
        best_x = o.x;
        best_y = o.y;
      }
    }
  }
  if (best_id >= 0) {
    id = best_id;
    x = best_x;
    y = best_y;
    Log("lua: PSTF_NearestTrigger() -> %X at %d,%d (party area %llX)", static_cast<unsigned>(id), x, y,
        static_cast<unsigned long long>(parea));
  }
  for (const int v : {id, x, y}) engine::LuaPushNumber(L, v);
  return 3;
}

}  // namespace

bool InstallWorldText(const IniMap& ini) {
  g_on = IniBool(ini, "text.world_size", true);
  const sym::Symbol* s = Find(sym::kRvaCTextSetText);
  if (!s || !CheckSymbol(*s)) {
    Log("text: CGameText::SetText differs from the manifest; world text size off");
    return false;
  }
  const sym::Symbol* c = Find(sym::kRvaCTextCtor);
  if (!c || !CheckSymbol(*c)) {
    Log("text: CGameText::CGameText differs from the manifest; world text size off");
    return false;
  }
  const uint64_t tramp = InlineHook(*s, sizeof sym::kCTextSetTextBytes, reinterpret_cast<void*>(&TextSetText));
  if (!tramp) {
    Log("text: CGameText::SetText could not be hooked; world text size off");
    return false;
  }
  const uint64_t ctram = InlineHook(*c, sym::kCTextCtorHookLen, reinterpret_cast<void*>(&TextCtor));
  if (!ctram) {
    Log("text: CGameText::CGameText could not be hooked; world text size off");
    return false;
  }
  g_settext = reinterpret_cast<SetTextFn>(tramp);
  g_ctor = reinterpret_cast<CtorFn>(ctram);
  g_installed = true;
  RegisterLive("text.world_size", &LiveWorldText);
  Log("text: world text size %s at CGameText::SetText and ::CGameText (interface %d, engine %d)",
      g_on ? "matches the interface text" : "vanilla for now", sym::kGuiTextBaseSize, sym::kWorldTextVanillaSize);
  return true;
}

void RegisterWorldTextProbes() {
  dev::AddLuaFunction("PSTF_WorldText", &LuaWorldText);
  dev::AddLuaFunction("PSTF_NearestTrigger", &LuaNearestTrigger);
}

}  // namespace pstf::worldtext