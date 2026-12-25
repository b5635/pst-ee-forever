// SPDX-License-Identifier: GPL-2.0-or-later
// The companion's picture beside the Biography window ([menu] bio_picture), pure text (no engine access): when the
// character sheet's Biography window (CHARACTER_BIOGRAPHY) is open, the member it shows gets their bestiary picture,
// the one the journal's bestiary shows for them (imageKnown, or the variant its script variable picks, as
// getBestiaryImage), in a framed plate (PFBIOFR.BAM, tools/make_narration_bams.py) beside the window.
// Who is shown: characters[currentID], as the window's own text; the member's bestiary entry comes from their
// animation's bestiary index (PSTF_SpriteBestiary, the turn-based HUD's cards read the same field), else from a
// bestiary entry with the member's name. No entry or no picture = no plate. Nothing in UI.MENU changes: the DLL's tick
// runs pstfBioTick(), which keeps PSTF_BIOPIC on the stack exactly while the Biography window is (and the switch is on).
// Unit test: tests/unit/test_bio_picture.cpp (the chunk runs in Lua 5.2 with a fake engine).
#pragma once
#include <string>

namespace pstf::menu {

// The plate (tools/make_narration_bams.py PFBIOFR): its size and the picture window in it. The window has the
// bestiary art's shape (316 x 492).
constexpr int kBioPlateW = 196, kBioPlateH = 290, kBioPicX = 14, kBioPicY = 14, kBioPicW = 168, kBioPicH = 262;

// The menu (Lua functions + PSTF_BIOPIC). on = PSTF_BIOPIC's start value (the plate shows only while it is 1).
inline std::string BioPictureMenu(bool on) {
  std::string m = "`\nPSTF_BIOPIC = ";
  m += on ? "1" : "0";
  m += "\nPSTF_BIO = { w = " + std::to_string(kBioPlateW) + ", h = " + std::to_string(kBioPlateH) +
       ", px = " + std::to_string(kBioPicX) + ", py = " + std::to_string(kBioPicY) + ", pw = " + std::to_string(kBioPicW) +
       ", ph = " + std::to_string(kBioPicH) + ", gap = 12 }";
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
-- where the plate goes: left of the Biography window, else right of it, else at the screen's left edge; centred on
-- the window's height and always on screen. PSTF_BIOPIC is align left top with no size of its own: screen px.
function pstfBioPlace()
	local sw, sh = Infinity_GetScreenSize()
	local B = PSTF_BIO
	local mx, my, mw, mh = Infinity_GetMenuArea('CHARACTER_BIOGRAPHY')
	if not (mx and my and mw and mh) or mw <= 0 or mh <= 0 then
		mw, mh = math.min(640, sw), math.min(480, sh)
		mx, my = (sw - mw) / 2, (sh - mh) / 2
	end
	local x
	if mx - B.gap - B.w >= 0 then x = mx - B.gap - B.w
	elseif mx + mw + B.gap + B.w <= sw then x = mx + mw + B.gap
	else x = 0 end
	local y = math.max(0, math.min(sh - B.h, my + (mh - B.h) / 2))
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
