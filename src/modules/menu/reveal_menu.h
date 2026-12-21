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
-- The 'Empty' hint ([locks] container_colors): the DLL's locks tick sets pstfCtnEmpty = {on, x, y} in UI px while
-- the real cursor is over an empty container (the engine's own pick); the label sits right of the cursor, above
-- the top of the cursor's sprite, so it never covers the container under the mouse.
function pstfEmptyText() return 'Empty' end
function pstfEmptyOn()
	local c = pstfCtnEmpty
	return c ~= nil and c.on == 1 and worldScreen ~= nil and e:GetActiveEngine() == worldScreen
end
-- The magnifier's own layout, run by the button's enabled every frame while this menu is on the stack: its spot
-- (the right end of the bottom bar where it always was) must not depend on the 'Empty' label running.
-- PSTF_REVEAL is align left top with no size of its own (like PSTF_TBC), so item areas are screen px.
-- The classic bar's combat mode plaque sits at this end of the bar (right of the Quickloot bar): the magnifier
-- goes right of it then, an 8 px gap instead of touching, its centre on the Quickloot bar's centre (10 px up
-- from the plaque's row). Where that would pass the screen's edge (a screen too narrow for plaque + magnifier
-- side by side) it lifts 40 px above the plaque instead. BG3 (the plaque is at the bar's left corner) and no
-- HUD (pstfBg3 nil): the magnifier stays 6 px over the bar.
function pstfRevealLayout()
	if not Infinity_IsMenuOnStack('PSTF_REVEAL') then return false end
	local sw, sh = Infinity_GetScreenSize()
	local ox, oy = math.floor((sw - 1024) / 2), sh - 125
	local x, y = ox + 986, oy
	if pstfBg3 == false and pstfModeAt then
		local gx = pstfModeAt[1] + pstfModeAt[3] + 8  -- right of the plaque, a clear gap
		if gx + 34 <= sw - 2 then
			x, y = gx, oy - 10  -- centre on the Quickloot bar's centre
		else
			y = oy - 40         -- too narrow for the two side by side: above the plaque
		end
	end
	Infinity_SetArea('pstfReveal', x, y, 34, 34)
	return pstfRevealShown()
end
-- The label's enabled, so it runs every frame while this menu is on the stack: it puts the hint beside the cursor.
function pstfEmptyTick()
	if not Infinity_IsMenuOnStack('PSTF_REVEAL') then return false end
	local on = pstfEmptyOn()
	if on then
		local c = pstfCtnEmpty
		Infinity_SetArea('pstfEmpty', (c.x or 0) + 30, (c.y or 0) - 26, 130, 22)
	else
		Infinity_SetArea('pstfEmpty', -200, -200, 1, 1)
	end
	return on
end
`
menu
{
	name 'PSTF_REVEAL'
	align left top
	ignoreEsc
	button
	{
		name "pstfReveal"
		area 986 0 34 34
		enabled "pstfRevealLayout()"
		bam "CIRCBUTT"
		sequence lua "pstfRevealSeq()"
		tooltip lua "pstfRevealTip()"
		action "pstfRevealClick()"
	}
	label
	{
		name "pstfEmpty"
		area -200 -200 1 1
		enabled "not pstfThru and pstfEmptyTick()"
		ignoreEvents
		text lua "pstfEmptyText()"
		text style "normal"
		text font "VOLLKORN"
		text point 15
		text shadow 1
		text color lua "0xD0D0D0"
		align left center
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
