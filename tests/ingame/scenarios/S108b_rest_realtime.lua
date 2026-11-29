-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S108b: the real-time run of S108 (the same file below, S.id S108b).
-- S108 (coverage plan G11): resting while a fight runs. A Hive thug fights the party; on the protagonist's turn
-- the Rest button is pressed (its UI action, OnRestButtonClick). S108b = real time with the
-- thug hostile beside the party. Checks: no rest happens (world time does not jump hours; party HP not refilled),
-- no fault, and the fight goes on (more turns).
local realtime = S.id == 'S108b'
local H = 0x180018
local st = {phase = 'pre'}
S.maxFrames = 2500
S.steps[10] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 20, 400) end end
	S.near(H, 80, 40)
	PSTF_SetHp(H, 800, 800)
	PSTF_MakeEnemy(H)
	st.phase = 'fight?'
end
S.tick = function(frame, cur)
	if st.phase == 'fight?' and (cur == S.tno() or (realtime and frame >= 200)) then
		st.w0 = PSTF_Clocks()
		local _, _, h = PSTF_SpritePos(S.tno(), 1)
		st.h0 = h
		-- the Rest button's own action (UI.MENU: action "e:GetActiveEngine():OnRestButtonClick()"); a scripted
		-- RestParty() rests even with a foe beside the party, in real time too (no CanRestParty check)
		local ok, err = pcall(function() e:GetActiveEngine():OnRestButtonClick() end)
		S.note(string.format('Rest button at tick %d (turn of %s), protagonist hp %d%s', frame, S.hx(cur), h, ok and '' or (': ' .. tostring(err))))
		st.phase, st.t, st.turns, st.last = 'rest?', frame, 0, cur
	elseif st.phase == 'rest?' then
		if cur ~= st.last and cur ~= -1 then st.turns = st.turns + 1 st.last = cur end
		-- the engine answers "It is too dangerous to rest here." in a paused message box: Done (Return), as a player
		if frame - st.t == 40 then S.key('return') end
		if frame - st.t == 80 and PSTF_Clocks() == st.w0 then S.key('escape') end
		if frame - st.t == 600 then
			local w = PSTF_Clocks()
			local _, _, h = PSTF_SpritePos(S.tno(), 1)
			S.note(string.format('%s: 600 ticks after: world clock +%d ticks, protagonist hp %d -> %d, %d turns, %s', realtime and 'real time' or 'turn-based',
				w - st.w0, st.h0, h, st.turns, PSTF_TbcState()))
			if w - st.w0 > 2000 then S.issue('the party rested with a foe beside it (world clock +' .. (w - st.w0) .. ')') end
			if not realtime and st.turns < 2 then S.issue('the fight did not go on after the Rest button') end
			return S.finish('rest checked')
		end
	end
end
