-- scenario: save=000700083 env=PSTF_TBC_NOFIGHT=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S89b: the real-time run of S89 (the same file below, S.id S89b).
-- S89 (coverage plan G8): a door script that reacts to being opened, opened on the protagonist's turn. AR0403 ar403d15
-- (0403DOOR: HarmlessOpened([EA=2]) & Global(Sybil_Quest,0) -> DestroyPartyItem("KeySybil",1); SetDoorLocked).
-- The door is unlocked, Sybil_Quest set 0; a thug fights the party; on his turn the protagonist opens it (OpenDoor).
-- S89b = real time. Checks: the door's block runs once in both (the door ends locked again: PSTF_Locks).
local function doorLocked()
	for id, kind, locked in string.gmatch(PSTF_Locks(S.tno(), 100000), '(%-?%d+):(%a+):(%-?%d+):[^;]*ar403d15;') do return tonumber(locked) end
	return -1
end
S.doorTurn{click = true, door = 'ar403d15', lock = false, foe = function() return 0x30003 end, foeAt = {100, 40}, realtime = S.id == 'S89b',
	pre = function() PSTF_EvalAs(S.tno(), 'SetGlobal("Sybil_Quest","GLOBAL",0)') end,
	tick = function(frame, cur, phase)
		if phase == 'walking' and not S.relocked and doorLocked() == 1 then
			S.relocked = frame
			S.note(string.format('%s: the door was opened and its script locked it again at tick %d (turn of %s)', S.id == 'S89b' and 'real time' or 'turn-based', frame, S.hx(cur)))
		end
	end,
	check = function() if not S.relocked then S.issue('the door script never ran (not locked again)') end end}
