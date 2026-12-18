// SPDX-License-Identifier: GPL-2.0-or-later
// The Reveal details button ([menu] reveal_button), pure text (no engine access): the tablet interface's magnifier as
// a small button of its own floating above the right end of the bottom bar. One click turns on the engine's highlight
// (worldScreen:SetHighlightEnabled: containers, doors and items lit as while Tab is held), another turns it off.
// Its menu PSTF_REVEAL opens and closes with WORLD_ACTIONBAR (pushed from its onOpen, popped from its onClose), so it
// is there whenever the bottom bar is, in fights or not; not with the touch bar, which has the magnifier already.
#pragma once
#include <string>

namespace pstf::menu {

// The menu (Lua functions + PSTF_REVEAL). on = PSTF_REVEAL's start value (the button shows only while it is 1).
inline std::string RevealMenu(bool on) {
  std::string m = "`\nPSTF_REVEAL = ";
  m += on ? "1" : "0";
  m += R"LUA(
function pstfRevealShown() return PSTF_REVEAL == 1 and worldScreen ~= nil and e:GetActiveEngine() == worldScreen end
function pstfRevealOn() return worldScreen:HighlightEnabled() end
function pstfRevealSeq() return pstfRevealOn() and 10 or 15 end
function pstfRevealTip()
	if pstfRevealOn() then return 'Reveal details: on (click to turn off)' end
	return 'Reveal details: show containers, doors and items, like holding Tab'
end
function pstfRevealClick()
	local on = not pstfRevealOn()
	worldScreen:SetHighlightEnabled(on)
	if PSTF_Note then PSTF_Note('menu: reveal details ' .. (on and 'on' or 'off') .. ' (button)') end
end
`
menu
{
	name 'PSTF_REVEAL'
	align center bottom
	size 1024 125
	ignoreEsc
	button
	{
		name "pstfReveal"
		area 986 0 34 34
		enabled "pstfRevealShown()"
		bam "CIRCBUTT"
		sequence lua "pstfRevealSeq()"
		tooltip lua "pstfRevealTip()"
		action "pstfRevealClick()"
	}
}
)LUA";
  return m;
}

// WORLD_ACTIONBAR's onOpen pushes PSTF_REVEAL (not with the touch bar), its onClose pops it. *added = both lines went in
// (a UI mod that rewrote the bar's menu may not have the spots: then the text comes back as it was).
inline std::string AddRevealPush(const std::string& ui, bool* added) {
  *added = false;
  const size_t menu = ui.find("name \"WORLD_ACTIONBAR\"");
  if (menu == std::string::npos) return ui;
  const size_t next = ui.find("\nmenu", menu);  // the next menu (a line that starts with it): both handlers must be before it
  // The line after `onOpen` / `onClose` and its opening quote (the game's UI.MENU has CRLF line ends).
  auto body = [&](const char* handler) -> size_t {
    const size_t h = ui.find(handler, menu);
    if (h == std::string::npos || (next != std::string::npos && h > next)) return std::string::npos;
    const size_t q = ui.find('"', h);
    const size_t eol = q == std::string::npos ? q : ui.find('\n', q);
    return eol == std::string::npos ? eol : eol + 1;
  };
  const size_t o_at = body("onOpen"), c_at = body("onClose");
  if (o_at == std::string::npos || c_at == std::string::npos) return ui;
  const std::string nl = ui.find("\r\n", menu) == ui.find('\n', menu) - 1 ? "\r\n" : "\n";
  const std::string push = "\t\tif not isTouchActionbar() then Infinity_PushMenu('PSTF_REVEAL') end" + nl;
  const std::string pop = "\t\tInfinity_PopMenu('PSTF_REVEAL')" + nl;
  std::string out = ui;
  if (c_at > o_at) {
    out.insert(c_at, pop);
    out.insert(o_at, push);
  } else {
    out.insert(o_at, push);
    out.insert(c_at, pop);
  }
  *added = true;
  return out;
}

}  // namespace pstf::menu
