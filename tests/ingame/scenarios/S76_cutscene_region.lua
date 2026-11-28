-- scenario: save=000700162 env=PSTF_TBC_AUTOPARTY=1 timeout=700
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S76 (coverage plan G5): a cutscene region entered by the walker whose turn it is. AR0610 "Cutscene Trigger 1"
-- (0610ICT1: HarmlessEntered(Player1) & Global(Trigit_Attack,0) -> StartCutSceneMode, StartCutScene("0610in1a"):
-- Spawn_Trigit = 1, the view on Player1, then 0610in1b). A Varg fights the party; the protagonist walks in on his
-- turn. Checks: cutscene mode starts in his walk, the fight hands back at once, no fight while it lasts, and a fight
-- runs again after it.
local cutAt, offAt, backAt, handAt
S.walkSpawn{region = 'Cutscene Trigger 1', from = {-260, 100}, foeAt = {60, 50}, count = 2, watch = 1500, foeCre = 'Varg',  -- the cutscene spawns 2 Trigits
	pre = function() PSTF_EvalAs(S.tno(), 'SetGlobal("Trigit_Attack","GLOBAL",0)') end,
	tick = function(frame, cur, phase)
		local c = PSTF_Cutscene()
		if not cutAt and c == 1 then cutAt = frame S.note(string.format('cutscene mode on at tick %d (phase %s, turn of %s)', frame, phase, S.hx(cur))) end
		if cutAt and not handAt and cur == -1 then handAt = frame S.note('the fight handed back ' .. (frame - cutAt) .. ' ticks after') end
		if cutAt and not offAt and c == 1 and cur ~= -1 and frame - cutAt > 3 then S.issue('a fight runs in cutscene mode') end
		if cutAt and not offAt and c == 0 then offAt = frame S.note('cutscene mode off after ' .. (frame - cutAt) .. ' ticks') end
		if offAt and not backAt and cur ~= -1 then backAt = frame S.note(string.format('a fight runs again %d ticks after the cutscene (%d combatants)', frame - offAt, S.fighters())) end
	end,
	check = function()
		S.note('Spawn_Trigit = ' .. tostring(S.globalValue('Spawn_Trigit', 'GLOBAL')))
		if not cutAt then S.issue('no cutscene from the region') end
		if cutAt and not handAt then S.issue('the fight did not hand back') end
		if offAt and not backAt then S.note('no fight after the cutscene (the Varg may be gone or far)') end
	end}
