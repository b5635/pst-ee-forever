-- scenario: save=000000126 env=PSTF_DLG_TEST=1,PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S181 (coverage plan G22): a fight starts while a screen is open (an ambush). A Hive thug beside the party turns
-- hostile (1) while the inventory is open (key i), (2) while Morte's dialogue runs (DMORTE). Checks: nobody acts
-- behind the screen (party HP unchanged, the thug does not move), the fight starts (or goes on) once the screen is
-- closed, nothing faults.
local H = 0x180018
S.maxFrames = 5000
local ph, t0, d = 'setup', 0, {}
local function hpSum() local s = 0 for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) s = s + (h or 0) end end return s end
S.steps[10] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.near(H, 70, 30)
	PSTF_SetHp(H, 3000, 3000)
	ph = 'inv'
end
function pstfDlgTest()
	if S.finished then return end
	local now = Infinity_GetClockTicks()
	local function go(p) ph, t0 = p, now end
	local ms = now - t0
	if ph == 'inv' and S.frame > 40 then S.key('i') go('inv_open')
	elseif ph == 'inv_open' and PSTF_Screen() ~= 'world' and ms > 500 then
		d.hp0, d.pos0 = hpSum(), {S.pos(H)}
		PSTF_MakeEnemy(H)
		S.note('thug hostile behind the inventory')
		go('inv_wait')
	elseif ph == 'inv_wait' and ms > 3000 then
		local x, y = S.pos(H)
		S.note(string.format('behind the inventory 3 s: party hp %d -> %d, thug moved %d px, fight %s', d.hp0, hpSum(), math.abs(x - d.pos0[1]) + math.abs(y - d.pos0[2]), PSTF_TbcState()))
		if hpSum() ~= d.hp0 then S.issue('the party was hurt behind the inventory') end
		S.key('i') go('inv_closed')
	elseif ph == 'inv_closed' and ms > 4000 then
		local cur = PSTF_TbcCurrent()
		S.note('4 s after the inventory closed: ' .. PSTF_TbcState())
		if cur == -1 then S.issue('no fight after the inventory closed') end
		go('end1')
	elseif ph == 'end1' and PSTF_TbcCurrent() ~= -1 then
		-- end that fight: the thug back to neutral far away, then the dialogue case
		PSTF_SetHp(H, 1, 3000) PSTF_StatusFxApply(H, 12, 20, 0, 0) go('wait_over')  -- 20 crushing damage: a real death
	elseif ph == 'wait_over' and PSTF_TbcCurrent() == -1 and ms > 1500 then
		d.H2 = 0x220022
		S.near(d.H2, 70, 30) PSTF_SetHp(d.H2, 3000, 3000)
		S.keepDialog = true
		PSTF_EvalAs(PSTF_PartyId(1), 'StartDialogOverride("DMORTE",Protagonist)', 1)
		go('dlg_open')
	elseif ph == 'dlg_open' and PSTF_InDialog() == 1 and ms > 600 then
		d.hp0, d.pos0 = hpSum(), {S.pos(d.H2)}
		PSTF_MakeEnemy(d.H2)
		S.note('thug hostile during the dialogue')
		go('dlg_wait')
	elseif ph == 'dlg_wait' and ms > 3000 then
		local x, y = S.pos(d.H2)
		S.note(string.format('during the dialogue 3 s: party hp %d -> %d, thug moved %d px, fight %s', d.hp0, hpSum(), math.abs(x - d.pos0[1]) + math.abs(y - d.pos0[2]), PSTF_TbcState()))
		if hpSum() ~= d.hp0 then S.issue('the party was hurt during the dialogue') end
		S.keepDialog = false  -- lib steps it closed
		go('dlg_closed')
	elseif ph == 'dlg_closed' and PSTF_InDialog() == 0 and ms > 4000 then
		S.note('4 s after the dialogue: ' .. PSTF_TbcState())
		if PSTF_TbcCurrent() == -1 then S.issue('no fight after the dialogue') end
		pstfDlgTest = nil
		return S.finish('ambush behind screens')
	elseif ph ~= 'setup' and ms > 20000 then S.issue('stuck in phase ' .. ph) pstfDlgTest = nil return S.finish('stuck') end
end
