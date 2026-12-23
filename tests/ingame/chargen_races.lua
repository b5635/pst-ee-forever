-- SPDX-License-Identifier: GPL-2.0-or-later
-- Character maker: every race the panel offers is made once (a mage where the body can cast, else a thief), joins, shows its
-- record sheet and inventory, and leaves again. The last one stays and the game is saved in slot 700 ("PSTF chargen"), then
-- loaded: name, face and abilities must be the same.
-- Run: as chargen.lua, with -Until 'chargen_races: ok|TEST FAIL' -Timeout 120.
local bad, t, wait, race, phase, id = false, 0, 30, 1, 'make', nil
local names = {}
local function fail(s) if not bad then bad = true PSTF_Note('chargen_races: TEST FAIL ' .. s) end end
local function inParty(i) for k = 0, 7 do if PSTF_PartyId(k) == i then return true end end return false end
local function eng() return e:GetActiveEngine() end
local P = {
	make = function()
		local r = pstfCgRaces[race]
		local b = r.casts and {0, 3, 0, 9, 9, 0} or {9, 9, 3, 0, 0, 0}
		local why = PSTF_CgCreate(r.id, r.casts and 3 or 2, (race - 1) % #pstfCgFaces + 1, 'Test ' .. r.id, b[1], b[2], b[3], b[4], b[5], b[6])
		if why ~= '' then return fail(r.id .. ' refused: ' .. why) end
		return 'joined', 45
	end,
	joined = function()
		local last, i, _, n = PSTF_CgState()
		id = i
		if last ~= 'joined' or not inParty(id) or n ~= 'Test ' .. pstfCgRaces[race].id then return fail(pstfCgRaces[race].id .. ': ' .. last .. ', ' .. n) end
		eng():OnLeftPanelButtonClick(4)
		return 'sheet', 12
	end,
	sheet = function() Infinity_OnPortraitLClick(5) return 'inventory', 25 end,
	inventory = function()
		local c = characters[currentID]
		if currentID ~= id or c.name ~= 'Test ' .. pstfCgRaces[race].id then return fail('record sheet of ' .. pstfCgRaces[race].id .. ' shows ' .. tostring(c and c.name)) end
		names[#names + 1] = pstfCgRaces[race].id .. ':' .. tostring(c.pstPortrait)
		eng():OnLeftPanelButtonClick(3)
		return 'back', 25
	end,
	back = function() eng():OnLeftPanelButtonClick(3) return 'leave', 20 end,
	leave = function()
		if race == #pstfCgRaces then return 'done', 5 end
		PSTF_EvalAs(id, 'LeaveParty()')
		return 'gone', 25
	end,
	gone = function()
		if inParty(id) then return fail(pstfCgRaces[race].id .. ' did not leave') end
		PSTF_EvalAs(id, 'DestroySelf()')
		race = race + 1
		return 'make', 10
	end,
	done = function() PSTF_Note('chargen_races: ok ' .. table.concat(names, ' ')) return nil end,
}
function pstfDlgTest()
	if bad or not phase then return end
	t = t + 1
	if t < wait then return end
	t = 0
	local ok, a, b = pcall(P[phase])
	if not ok then return fail(phase .. ' ' .. race .. ': ' .. tostring(a)) end
	phase, wait = a, b
end
PSTF_Note('chargen_races: go')
