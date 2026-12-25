// SPDX-License-Identifier: GPL-2.0-or-later
// The companion's picture in the Biography window ([menu] bio_picture), pure text (no engine access): when the
// character sheet's Biography window (CHARACTER_BIOGRAPHY) is open, the member it shows gets their bestiary picture,
// the one the journal's bestiary shows for them (imageKnown, or the variant its script variable picks, as
// getBestiaryImage), in a framed plate (PFBIOFR.BAM, tools/make_narration_bams.py) in the wheel left of the text, over the
// emblem there. A window of another shape (another UI mod's) has no such wheel: the plate goes beside it.
// Who is shown: characters[currentID], as the window's own text; the member's bestiary entry comes from their
// animation's bestiary index (PSTF_SpriteBestiary, the turn-based HUD's cards read the same field), else from a
// bestiary entry with the member's name. No entry or no picture = no plate. Nothing in UI.MENU changes: the DLL's tick
// runs pstfBioTick(), which keeps PSTF_BIOPIC on the stack exactly while the Biography window is (and the switch is on).
// Unit test: tests/unit/test_bio_picture.cpp (the chunk runs in Lua 5.2 with a fake engine).
#pragma once
#include <string>

namespace pstf::menu {

// The plate (tools/make_narration_bams.py PFBIOFR): its size and the picture window in it. The window has the
// bestiary art's shape (316 x 492). Its corners stay inside the wheel's ring (POPUP4.MOS: hub at 188,187, dark out to
// about 157 px), and it ends left of the text box (x 284).
constexpr int kBioPlateW = 176, kBioPlateH = 260, kBioPicX = 14, kBioPicY = 14, kBioPicW = 148, kBioPicH = 232;
// The game's own window (the size the wheel's place is known for) and the wheel's hub in it.
constexpr int kBioWinW = 766, kBioWinH = 593, kBioHubX = 188, kBioHubY = 187;

// The menu (Lua functions + PSTF_BIOPIC). on = PSTF_BIOPIC's start value (the plate shows only while it is 1).
inline std::string BioPictureMenu(bool on) {
  std::string m = "`\nPSTF_BIOPIC = ";
  m += on ? "1" : "0";
  m += "\nPSTF_BIO = { w = " + std::to_string(kBioPlateW) + ", h = " + std::to_string(kBioPlateH) +
       ", px = " + std::to_string(kBioPicX) + ", py = " + std::to_string(kBioPicY) + ", pw = " + std::to_string(kBioPicW) +
       ", ph = " + std::to_string(kBioPicH) + ", gap = 12, ww = " + std::to_string(kBioWinW) + ", wh = " + std::to_string(kBioWinH) +
       ", hx = " + std::to_string(kBioHubX) + ", hy = " + std::to_string(kBioHubY) + " }";
  m += R"LUA(
pstfBio = pstfBio or { image = '', why = nil }
-- the picture of one bestiary entry: the variant its script variable picks, else imageKnown (as getBestiaryImage)
function pstfBioEntryImage(c)
	if not c then return '' end
	local ref = nil
	if c.iglobal then ref = c['imageKnown' .. Infinity_GetScriptVarInt(c.iglobal)]
	elseif c.global then ref = c['imageKnown' .. Infinity_GetScriptVarInt(c.global)] end
	return ref or c.imageKnown or ''
end
-- the bestiary entry of the member the window shows: by their animation's bestiary index, else by name
function pstfBioEntry()
	if not bestiary or currentID == nil then return nil, 'nobody shown' end
	if PSTF_CgOurs and (PSTF_CgOurs(currentID)) == 1 then return nil, 'a made character has none' end
	local c = characters and characters[currentID]
	local idx = PSTF_SpriteBestiary and PSTF_SpriteBestiary(currentID) or -1
	if idx and idx >= 0 then
		for _, v in pairs(bestiary) do
			if v.index == idx and not v.placeholder then return v, 'bestiary index ' .. idx end
		end
	end
	local name = c and c.name and string.lower(tostring(c.name)) or ''
	if name ~= '' then
		for _, v in pairs(bestiary) do
			if v.name and not v.placeholder then
				local n = string.lower(Infinity_FetchString(v.name) or '')
				if n ~= '' and (n == name or string.find(n, name, 1, true)) then
					return v, 'name ' .. n
				end
			end
		end
	end
	return nil, 'no bestiary entry (index ' .. tostring(idx) .. ', name ' .. name .. ')'
end
function pstfBioWanted()
	return PSTF_BIOPIC == 1 and Infinity_IsMenuOnStack('CHARACTER_BIOGRAPHY') and true or false
end
-- from the DLL's tick: PSTF_BIOPIC is up exactly while the Biography window is and the member has a picture
function pstfBioTick()
	local want = pstfBioWanted()
	local key = want and tostring(currentID) or nil
	if key ~= pstfBio.key then
		pstfBio.key = key
		pstfBio.image = ''
		if want then
			local c, why = pstfBioEntry()
			pstfBio.image = pstfBioEntryImage(c)
			if PSTF_Note then
				PSTF_Note('menu: biography picture ' .. (pstfBio.image ~= '' and (pstfBio.image .. ' (' .. why .. ')') or ('none: ' .. why)))
			end
		end
	end
	want = want and pstfBio.image ~= ''
	local on = Infinity_IsMenuOnStack('PSTF_BIOPIC')
	if want and not on then Infinity_PushMenu('PSTF_BIOPIC') elseif on and not want then Infinity_PopMenu('PSTF_BIOPIC') end
end
-- where the plate goes: on the wheel's hub in the game's own window; beside a window of another size: left of it, else
-- right of it, else at the screen's left edge, centred on its height. Always on screen. The engine says 0,0 for a centred
-- menu (its place comes from the align, not from the area), so that one is centred here. PSTF_BIOPIC is align left top with no size of its own: screen px.
function pstfBioPlace()
	local sw, sh = Infinity_GetScreenSize()
	local B = PSTF_BIO
	local mx, my, mw, mh = Infinity_GetMenuArea('CHARACTER_BIOGRAPHY')
	if not (mx and my and mw and mh) or mw <= 0 or mh <= 0 then
		mw, mh = math.min(640, sw), math.min(480, sh)
		mx, my = 0, 0
	end
	if mx == 0 and my == 0 then mx, my = (sw - mw) / 2, (sh - mh) / 2 end
	local x
	local y = my + (mh - B.h) / 2
	if mw == B.ww and mh == B.wh then x, y = mx + B.hx - B.w / 2, my + B.hy - B.h / 2
	elseif mx - B.gap - B.w >= 0 then x = mx - B.gap - B.w
	elseif mx + mw + B.gap + B.w <= sw then x = mx + mw + B.gap
	else x = 0 end
	x = math.max(0, math.min(sw - B.w, x))
	y = math.max(0, math.min(sh - B.h, y))
	return math.floor(x), math.floor(y)
end
function pstfBioLayout()
	if not Infinity_IsMenuOnStack('PSTF_BIOPIC') or pstfBio.image == '' then return false end
	local x, y = pstfBioPlace()
	local B = PSTF_BIO
	Infinity_SetArea('pstfBioPlate', x, y, B.w, B.h)
	Infinity_SetArea('pstfBioPic', x + B.px, y + B.py, B.pw, B.ph)
	return true
end
function pstfBioHasPic() return Infinity_IsMenuOnStack('PSTF_BIOPIC') and pstfBio.image ~= '' end
`
menu
{
	name 'PSTF_BIOPIC'
	align left top
	ignoreEsc
	button
	{
		name "pstfBioPlate"
		area 0 0 1 1
		enabled "pstfBioLayout()"
		bam "PFBIOFR"
		frame 0
		ignoreEvents
	}
	label
	{
		name "pstfBioPic"
		area 0 0 1 1
		enabled "pstfBioHasPic()"
		mosaic lua "pstfBio.image"
		align center center
		ignoreEvents
	}
}
)LUA";
  return m;
}

}  // namespace pstf::menu
