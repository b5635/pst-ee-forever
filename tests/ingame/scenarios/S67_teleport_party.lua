-- scenario: save=000700162 env=PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S67 (coverage plan G6): the party is teleported by the area script while a fight runs. AR0610#0:
-- Global(Ravel_Curst_Portal,2) -> TeleportParty to AR0700 (Curst). A Varg fights the party; after a round the
-- variable is set. Checks: the party lands in the new area, the fight is over there (PSTF_TbcState idle, no
-- combatants, nobody held: the party walks when ordered), no fault.
local area0, changedAt, walked
S.varSpawn{count = 0, foeCre = 'Varg', watch = 900,
	set = function() area0 = PSTF_AreaRes() PSTF_EvalAs(S.runner(), 'SetGlobal("Ravel_Curst_Portal","GLOBAL",2)') end}
local inner = S.tick
S.tick = function(frame, cur, started)
	local a = PSTF_AreaRes()
	if area0 and not changedAt and a ~= area0 and a ~= '' then
		changedAt = frame
		S.note(string.format('area %s -> %s at tick %d (fight %s)', area0, a, frame, S.hx(cur)))
	end
	if changedAt and frame - changedAt == 60 then
		local st = PSTF_TbcState()
		S.note('60 ticks after: ' .. st .. ', combatants ' .. S.fighters())
		if st:sub(1, 7) == 'running' then S.issue('a fight still runs after the teleport: ' .. st) end
		local x, y = S.pos(S.tno())
		S.tx, S.ty = x, y
		PSTF_EvalAs(S.tno(), string.format('MoveToPoint([%d.%d])', x + 120, y), 1)
	end
	if changedAt and frame - changedAt == 150 then
		local x, y = S.pos(S.tno())
		S.note(string.format('the protagonist walked %d px in the new area', math.abs(x - S.tx)))
		if math.abs(x - S.tx) < 40 then S.issue('the protagonist is held after the teleport') end
		return S.finish('teleported')
	end
	if not changedAt then return inner(frame, cur, started) end
end
