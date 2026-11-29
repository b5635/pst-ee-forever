-- scenario: save=000000126 env= timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S164 (coverage plan G14): the quick weapon and quick item slots on a party turn (party AI off). The Nameless One's
-- turn 1: Bandages put in quick item slot SLOT_MISC0 (15) and used from there (UseItemSlot); turn 2: weapon slot 2
-- chosen (SelectWeaponAbility(SLOT_WEAPON1 36, 0)), then nothing. Checks: the quick
-- item use spends the turn's action (G12: UseItem class = turn), the weapon switch does not (vanilla: instant).
local H = 0x180018
S.maxFrames = 4000
local st = {turn = 0}
S.steps[10] = function()
	PSTF_SetHp(S.tno(), 200, 400)
	S.near(H, 90, 40)
	PSTF_SetHp(H, 3000, 3000)
	PSTF_MakeEnemy(H)
end
local last, ts = -2, 0
S.tick = function(frame, cur)
	if frame < 30 then return end
	local tno = S.tno()
	if cur ~= last then
		if st.pend and last == tno then
			S.note(string.format('%s: action used %s, hp %d -> %d', st.pend, tostring(st.used), st.hp0, select(3, PSTF_SpritePos(tno, 1))))
			if st.pend == 'quick item' and not st.used then S.issue('the quick item use did not spend the action') end
			if st.pend == 'weapon switch' and st.used then S.issue('the weapon switch spent the action') end
			st.pend = nil
			if st.turn >= 2 then return S.finish('quick slots') end
		end
		last, ts = cur, frame
		if cur == tno then
			st.turn = st.turn + 1
			st.used, st.hp0 = false, select(3, PSTF_SpritePos(tno, 1))
			if st.turn == 1 then
				st.pend = 'quick item'
				PSTF_EvalAs(tno, 'GiveItemCreate("BANDAGE",Myself,0,0,0)', 1)
				PSTF_EvalAs(tno, 'XEquipItem("BANDAGE",Myself,15,TRUE)', 0)
				PSTF_EvalAs(tno, 'UseItemSlot(Myself,15)', 0)
			elseif st.turn == 2 then
				st.pend = 'weapon switch'
				PSTF_EvalAs(tno, 'SelectWeaponAbility(36,0)', 1)
			end
		elseif cur ~= -1 and S.isParty(cur) then st.endAt = frame + 3 end
	end
	if cur == tno and st.pend then
		local _, _, _, used, acting = PSTF_TbcCurrent()
		if used == 1 or used == true then st.used = true end
		if frame - ts == 120 then PSTF_EndTurn() end
	end
	if st.endAt and frame == st.endAt then PSTF_EndTurn() st.endAt = nil end
end
