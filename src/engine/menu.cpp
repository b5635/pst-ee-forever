// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/menu.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "core/text_en.h"
#include "core/tick.h"
#include "core/ui_mods.h"
#include "engine/lua.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

// Engine CString (MFC layout): one char* to refcounted data.
struct CStr {
  char* p;
};
using CopyFn = CStr*(__fastcall*)(CStr*, const CStr*);
using CtorFn = CStr*(__fastcall*)(CStr*, const char*);

CopyFn g_copy = nullptr;
std::string& Extra() {
  static std::string s;
  return s;
}
std::vector<MenuTransform>& Transforms() {
  static std::vector<MenuTransform> v;
  return v;
}
CStr g_keep{nullptr};  // our reference keeps the combined text alive: tokens point into it
int g_loads = 0;       // UI.MENU loads seen (the engine may load it again)
int g_checked = 0;     // loads whose marks were checked
uint64_t g_load_frame = 0, g_frame = 0;

CStr* __fastcall MenuCopy(CStr* out, const CStr* src) {
  if ((Extra().empty() && Transforms().empty()) || !src || !src->p) return g_copy(out, src);
  std::string ui(src->p);
  const std::string mods = UiModsLine(DetectUiMods(ui));
  if (!mods.empty()) Log("menu: %s", mods.c_str());
  for (MenuTransform fn : Transforms()) ui = fn(ui);
  // marks at the start and the end of our part: MarkTick reads how much of it loaded
  // pstfT / pstfTx first: every Lua chunk of ours reads its player texts from it (core/text.h TextLua)
  const std::string text = ui + "\n" + MenuMark(1) + "`\n" + TextLua() + "`\n" + Extra() + MenuMark(2) + "\n";
  ++g_loads;
  g_load_frame = g_frame;
  reinterpret_cast<CtorFn>(Va(sym::kRvaCStringCtor))(out, text.c_str());  // refcount 1
  g_copy(&g_keep, out);  // refcount 2: survives the caller's release (old g_keep leaks: tiny, rare)
  Log("menu: UI.MENU %zu bytes + %zu bytes of pst_forever menus", std::strlen(src->p), Extra().size());
  return out;
}

// A second after a load: how much of our menu text the engine loaded (pstfMenuOurs, MenuMark). When it stopped
// before our part or inside it, the log says so and the player gets one line on screen.
void MarkTick(uint64_t) {
  ++g_frame;
  if (g_checked == g_loads || g_frame - g_load_frame < 60) return;
  g_checked = g_loads;
  const std::string err = LuaDoString("if pstfMenuOurs ~= 2 then error('pstfMenuOurs=' .. tostring(pstfMenuOurs), 0) end");
  const size_t eq = err.find("pstfMenuOurs=");
  const std::string value = err.empty() ? "2" : eq == std::string::npos ? "?" : err.substr(eq + 13);
  bool problem = false;
  const std::string line = MenuLoadedLine(value, &problem);
  Log("menu: %s%s", line.c_str(), eq == std::string::npos && !err.empty() ? (" (check failed: " + err + ")").c_str() : "");
  if (problem && eq != std::string::npos)
    LuaDoString(("if Infinity_DisplayString then Infinity_DisplayString(" + LuaQuote(Tx(T::menu_not_loaded)) + ") end").c_str());
}

}  // namespace

void AddMenuText(const std::string& menu_text) { Extra() += menu_text + "\n"; }
void AddMenuTransform(MenuTransform fn) { Transforms().push_back(fn); }

bool InstallMenuHook() {
  if (g_copy) return true;
  const sym::Symbol* site = nullptr;
  const sym::Symbol* ctor = nullptr;
  for (const auto& s : sym::kAll) {
    if (s.rva == sym::kRvaMenuCopyCall) site = &s;
    if (s.rva == sym::kRvaCStringCtor) ctor = &s;
  }
  if (!site || !ctor || !CheckSymbol(*ctor)) return false;
  const uint64_t original = RedirectCall(*site, reinterpret_cast<void*>(&MenuCopy));
  if (original != sym::kVaCStringCopy) {
    Log("menu: uiLoadMenu copy site not patched (target %llX)", static_cast<unsigned long long>(original));
    return false;
  }
  g_copy = reinterpret_cast<CopyFn>(original);
  AddTickHandler(&MarkTick, "menu marks");
  Log("menu: UI.MENU hook installed at %llX", static_cast<unsigned long long>(sym::kImageBase + site->rva));
  return true;
}

}  // namespace pstf::engine
