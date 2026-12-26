// SPDX-License-Identifier: GPL-2.0-or-later
// The in-game options window's menu (pure text: compiled by tests/unit/test_lua_syntax.cpp).
#include "modules/options/options_menu.h"

#include "modules/options/options_view.h"

namespace pstf::options {
namespace {

std::string LabelItem(char g, int i) {
  const std::string n = std::string(1, g) + std::to_string(i);
  std::string align = "left center", extra;
  int pt = 13;
  switch (g) {
    case 'H': pt = 26, extra = "\t\ttext font \"EXOCET\"\n\t\ttext shadow 1\n"; break;
    case 'T': pt = 20; break;
    case 'N': pt = 15, align = "center center"; break;
    case 'C': pt = 16; break;
    case 'R': align = "right center"; break;
    case 'M': align = "center center"; break;
    case 'K': pt = 15, align = "center center"; break;
    case 'P': pt = 11; break;
    default: break;
  }
  if (g == 'B')
    return "\ttext\n\t{\n\t\tname \"" + n + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfO.e." + n + "\"\n\t\ttext lua \"pstfO.t." + n +
           "\"\n\t\ttext style \"normal\"\n\t\ttext point 14\n\t\ttext useFontZoom 0\n\t\ttext color lua \"pstfO.c." + n +
           "\"\n\t\tscrollbar 'CGSCRL1'\n\t}\n";
  return "\tlabel\n\t{\n\t\tname \"" + n + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfO.e." + n + "\"\n\t\ttext lua \"pstfO.t." + n +
         "\"\n\t\ttext style \"normal\"\n\t\ttext point " + std::to_string(pt) + "\n" + extra + "\t\ttext align " + align +
         "\n\t\ttext useFontZoom 0\n\t\ttext color lua \"pstfO.c." + n + "\"\n\t\tignoreEvents\n\t}\n";
}

const char kLua[] = R"LUA(
pstfOptButtonText = pstfTx('panel.button')
if uiStrings then uiStrings.PSTF_OPTIONS_BUTTON = 'Planescape: Torment Forever' end
pstfO = pstfO or { t = {}, e = {}, c = {} }
function pstfOOpen()
	pstfO = { t = {}, e = {}, c = {} }
	Infinity_PlaySound('int_10')
	PSTF_OptOpen()
end
function pstfOClose()
	if Infinity_IsMenuOnStack('PSTF_OPTIONS') then
		Infinity_PlaySound('int_10')
		Infinity_PopMenu('PSTF_OPTIONS')
	end
end
function pstfOTick()
	local sw, sh = Infinity_GetScreenSize()
	Infinity_SetArea('pstfOBg', 0, 0, sw, sh)
	Infinity_SetArea('pstfOChrome', 0, 0, sw, sh)
	local rec, cmd = PSTF_OptFrame(sw, sh)
	if rec ~= '' then
		pstfO.e = {}
		for r in string.gmatch(rec, '([^\30]*)\30') do
			local f = {}
			for v in string.gmatch(r .. '\31', '([^\31]*)\31') do f[#f + 1] = v end
			if #f >= 7 then
				local n = f[1]
				Infinity_SetArea(n, tonumber(f[2]), tonumber(f[3]), tonumber(f[4]), tonumber(f[5]))
				pstfO.c[n] = tonumber(f[6])
				pstfO.t[n] = table.concat(f, '\31', 7)
				pstfO.e[n] = true
			end
		end
	end
	for c in string.gmatch(cmd or '', '([^;]+);') do
		if c == 'close' then pstfOClose()
		elseif string.sub(c, 1, 4) == 'snd:' then Infinity_PlaySound(string.sub(c, 5)) end
	end
	return true
end
function pstfODraw()
	local sw, sh = Infinity_GetScreenSize()
	return PSTF_OptDraw(sw, sh)
end
)LUA";

}  // namespace

std::string OptionsWindowMenu() {
  std::string m = "`\n" + std::string(kLua) + "\n`\n";
  m += "menu\n{\n\tname 'PSTF_OPTIONS'\n\talign left top\n\tmodal\n\tignoreEsc\n\tonOpen \"pstfOOpen()\"\n\tonClose \"PSTF_OptClose()\"\n";
  m += "\tbutton\n\t{\n\t\tname \"pstfOBg\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfOTick()\"\n\t\tsound \"\"\n\t\taction \"\"\n\t}\n";
  m += "\tlabel\n\t{\n\t\tname \"pstfOChrome\"\n\t\tarea 0 0 1 1\n\t\tbam \"PFVBLANK\"\n\t\tframe lua \"pstfODraw()\"\n\t\tignoreEvents\n\t}\n";
  for (char g : std::string("HTNCLRMKP"))
    for (int i = 1; i <= SlotCount(g); ++i) m += LabelItem(g, i);
  m += LabelItem('B', 1);
  m += "\tbutton\n\t{\n\t\tname \"pstfOEsc\"\n\t\tarea 0 0 0 0\n\t\ton escape\n\t\tsound \"\"\n\t\taction \"pstfOClose()\"\n\t}\n";
  m += "}\n";
  return m;
}

}  // namespace pstf::options
