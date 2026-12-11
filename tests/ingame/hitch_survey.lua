-- SPDX-License-Identifier: GPL-2.0-or-later
-- Stutter survey of things a player does early in a session, each the first time and again: the inventory, record,
-- mage and priest screens, the journal (key J), the in-game options window, and a first spell cast (Dak'kon's Magic
-- Missile at Morte, effects and lighting). Each step notes PSTF_Perf over its 2.5 s (hitches, worst, what took it).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hitch_survey.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'hitch_survey: ok|TEST FAIL' -Close -Timeout 300
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local function name(id)
	local _, _, _, _, ref = PSTF_SpritePos(id, 1)
	return ref and Infinity_FetchString(ref) or tostring(id)
end
local function panel(n) return function() e:GetActiveEngine():OnLeftPanelButtonClick(n) end end
local function world() return function() e:GetActiveEngine():OnLeftPanelButtonClick(0) end end
local dak, morteSlot = -1, -1

local steps = {
	{'settle after the load', function() end},
	{'inventory, first open', panel(3)}, {'inventory closed', panel(3)},
	{'inventory, second open', panel(3)}, {'inventory closed', panel(3)},
	{'record, first open', panel(4)}, {'record closed', panel(4)},
	{'mage spells, first open', panel(5)}, {'mage spells closed', panel(5)},
	{'priest spells, first open', panel(6)}, {'priest spells closed', panel(6)},
	{'journal, first open', function() PSTF_Input('key j') end}, {'journal closed', function() PSTF_Input('key j') end},
	{'options window, first open', function() Infinity_PushMenu('PSTF_OPTIONS') end},
	{'options window closed', function() Infinity_PopMenu('PSTF_OPTIONS') end},
	{'options window, second open', function() Infinity_PushMenu('PSTF_OPTIONS') end},
	{'options window closed', function() Infinity_PopMenu('PSTF_OPTIONS') end},
	{'Dak\'kon levels up', function()
		for s = 0, 7 do
			local id = PSTF_PartyId(s)
			if id and id ~= -1 then
				if name(id):find('Dak') then dak = id end
				if name(id):find('Morte') then morteSlot = s end
			end
		end
		if dak == -1 or morteSlot == -1 then return fail("Dak'kon and Morte must be in the party") end
		PSTF_EvalAs(dak, 'AddXPObject(Myself,3000000)')
	end},
	{'first Magic Missile', function() PSTF_EvalAs(dak, 'SpellNoDec(Player' .. (morteSlot + 1) .. ',2107)') end},
	{'second Magic Missile', function() PSTF_EvalAs(dak, 'SpellNoDec(Player' .. (morteSlot + 1) .. ',2107)') end},
}

local i, t, acted = 0, now(), true
function pstfDlgTest()
	local ms = now() - t
	if not acted then  -- PSTF_Perf flags hitches only after 8 frames of a reset: reset first, act 300 ms later
		if ms < 300 then return end
		acted = true
		steps[i][2]()
		return
	end
	if ms < 2800 then return end
	if i > 0 then note(('hitch_survey: %s: %s'):format(steps[i][1], tostring(PSTF_Perf()))) end
	i = i + 1
	if i > #steps then
		note('hitch_survey: ok')
		pstfDlgTest = nil
		return
	end
	PSTF_Perf(1)
	acted = false
	t = now()
end
