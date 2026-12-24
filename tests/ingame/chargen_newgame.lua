-- SPDX-License-Identifier: GPL-2.0-or-later
-- Character maker: one made at the main menu comes into a NEW game (New Life): it must wait for the Nameless One's own creation screen, the
-- opening and Morte's dialogue, then join. Runs at the start screen (PSTF_START_LUA), launch.ps1's second run of it is ignored.
-- Run: as chargen_screens.lua, with this file in both places and -Until 'chargen_newgame: ok|TEST FAIL'.
if pstfCgNewRun then return end
pstfCgNewRun = true
pstfCgLevelAuto = false -- no Level Up of its own as part of the making (chargen_screens.h): this test goes on in the world
local step, t, bad, t0 = 1, 0, false, 0
local function check(ok, s) if not ok and not bad then bad = true PSTF_Note('chargen_newgame: TEST FAIL ' .. s) end return ok end
local steps = {
	{ 60, function()
		pstfCgOpen(true)
		pstfCgHubGo(1) pstfCgRowPick(1) pstfCgDone()
		pstfCgHubGo(2) pstfCgRowPick(5) pstfCgDone()
		pstfCgHubGo(3) for a, n in ipairs({ 9, 3, 9 }) do for _ = 1, n do pstfCgMore(a) end end pstfCgDone()
		pstfCgHubGo(4) for i = 1, 5 do pstfCgMore(i) pstfCgMore(i) end pstfCgDone()
		pstfCgHubGo(5) pstfCgDone() pstfCgDone()
		pstfCgHubGo(6) pstfCgName = 'Kaelith' pstfCgDone()
		check(pstfCgReady(), 'not ready: ' .. pstfCg.done .. ' ' .. pstfCgProblem())
		pstfCgAccept()
	end },
	{ 60, function()
		check(pstfCgWaiting, 'the character does not wait')
		Infinity_PopMenu('START_MAIN')
		startEngine:SetEngineState(0)
		startEngine:OnNewGameButtonClick()
	end },
	{ 120, function()
		if not check(Infinity_IsMenuOnStack('CHARGEN'), "the Nameless One's own screen did not open") then return end
		createCharScreen:SetCurrentStep(8)
		for i = 1, 6 do for _ = 1, (i <= 3 and 4 or 3) do createCharScreen:OnAbilityPlusMinusButtonClick(i, true) end end
		check(createCharScreen:IsDoneButtonClickable(), 'the Nameless One is not ready, points left ' .. tostring(chargen.extraAbilityPoints))
		createCharScreen:OnDoneButtonClick()
		if Infinity_IsMenuOnStack('CHARGEN') then
			createCharScreen:SetCurrentStep(18)
			createCharScreen:AcceptCharacter(3)
			createCharScreen:OnDoneButtonClick()
		end
	end },
	{ 1, function() -- through Morte's dialogue: the last reply each time
		t0 = t0 + 1
		if t0 % 20 == 0 and dialogTable ~= nil then -- Show More and Continue by the button's own function, else the last reply
			local reply
			for _, r in ipairs(dialogTable) do reply = r.marker or reply end
			pcall(function()
				if hasDialogResponse and #dialogOverflowTable == 0 and reply then worldScreen:OnDialogReplyClick(reply) else onDialogButtonClick() end
			end)
		end
		local last = PSTF_CgState()
		if last == 'joined' then return end
		if last ~= '' and last ~= 'none' and last ~= 'on the way' then return check(false, last) end
		return check(t0 < 16000, 'never joined: ' .. tostring(last)) and false
	end },
	{ 60, function()
		local _, id, _, name = PSTF_CgState()
		local n = 0
		for i = 0, 7 do if PSTF_PartyId(i) > 0 then n = n + 1 end end
		PSTF_Note('chargen_newgame: ' .. tostring(name) .. ' joined, party of ' .. n)
		if check(name == 'Kaelith' and n >= 2, 'joined as ' .. tostring(name) .. ', party of ' .. n) then PSTF_Note('chargen_newgame: ok') end
	end },
}
function pstfDlgTest()
	if bad or not steps[step] then return end
	t = t + 1
	if t < steps[step][1] then return end
	t = 0
	local s = step
	step = step + 1
	local ok, res = pcall(steps[s][2])
	if not ok then check(false, 'step ' .. s .. ': ' .. tostring(res))
	elseif res == false then step = s -- not yet
	else PSTF_Note('chargen_newgame: step ' .. s) end
end
PSTF_Note('chargen_newgame: go')
