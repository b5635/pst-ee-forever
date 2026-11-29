-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S87b: the real-time run of S87 (the same file below, S.id S87b).
-- S87 (coverage plan G8): a door's own dialogue mid-fight. Hive ar0400d1 (0400DOOR: FailedToOpen([EA=2]) &
-- GlobalLT(Know_Painted_Door,3) -> Dialogue([EA=2])). The door is locked (key only); a Hive thug fights the party;
-- on his turn the protagonist tries to open it (OpenDoor). Checks: the door's dialogue opens in his turn, is stepped
-- closed, and the fight goes on afterwards.
S.doorTurn{click = true, door = 'ar0400d1', lock = true, foe = function() return 0x180018 end, foeAt = {80, 60}, realtime = S.id == 'S87b',
	pre = function()  -- the save has 3: the door's block needs < 3
		S.note('Know_Painted_Door = ' .. tostring(S.globalValue('Know_Painted_Door', 'GLOBAL')) .. ', set 0')
		PSTF_EvalAs(S.tno(), 'SetGlobal("Know_Painted_Door","GLOBAL",0)')
	end,
	check = function()
		local d = S.doorDlg
		if not d.opened then S.issue('the door dialogue never opened') end
		if d.opened and not d.closed then S.issue('the door dialogue never closed') end
		S.note(d.turnsAfter .. ' turns after the dialogue')
		if d.closed and d.turnsAfter < 1 and S.fighters() > 0 then S.issue('the fight did not go on after the dialogue') end
	end}
