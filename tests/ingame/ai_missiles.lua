-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] ai_missiles: Hezobol (a mage of level 10, spawned without his scripts) casts Ice Knife (5 knives) and Force Missiles (2) on his own turns, all-spells save 000000990.
-- Off = the engine's way: one missile, the others never thrown (its count may stay up: nobody reads it). On: all of them in the same turn. Last, his target
-- dies in the middle of the knives: the rest fly at somebody else. Counts casts and throws, never the missiles in the area: a
-- knife that hits is gone at once, one that misses stays on the ground.
--   tools\itest.ps1 -Save 000000990 -Lua tests\ingame\ai_missiles.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'ai_missiles: ok|TEST FAIL' -Timeout 200
-- Probe PSTF_AiMissiles([on]) -> on, casts with more to throw, thrown by us, lost, the last one's target.
local foe = -1
local before_spawn = {}
local victim, others, at_kill = -1, 0, 0  -- missiles at somebody else after the victim died
local cases = {
	{ on = 0, spell = 2207, extra = 4, name = 'Ice Knife, off' },
	{ on = 1, spell = 2207, extra = 4, name = 'Ice Knife, on' },
	{ on = 0, spell = 2405, extra = 1, name = 'Force Missiles, off' },
	{ on = 1, spell = 2405, extra = 1, name = 'Force Missiles, on' },
	{ on = 1, spell = 2207, extra = 4, name = 'target dies', kill = true },
}
local f, i, was, inturn, at, casts0, before, killed = 0, 1, -1, false, 0, 0, 0, false
local function fail(m) PSTF_Note('TEST FAIL: ai_missiles: ' .. m) pstfTestTick = nil end
function pstfTestTick()
	f = f + 1
	local me = PSTF_PartyId(0)
	if f == 3 then
		for sid in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do before_spawn[sid] = true end
		local x, y = PSTF_SpritePos(me, 1)
		PSTF_EvalAs(me, string.format('CreateCreature("HEZOBOL",[%d.%d],0)', math.floor(x + 170), math.floor(y)), 1)
	elseif f > 4 and foe == -1 then
		for sid in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do
			if not before_spawn[sid] then foe = tonumber(sid) end  -- his script name is None
		end
		if foe == -1 and f > 60 then return fail('no Hezobol') end
		if foe == -1 then return end
		f = 8
		for l = 0, 7 do PSTF_EvalAs(foe, 'ChangeAIScript("",' .. l .. ')', l == 0 and 1 or 0) end
	elseif f == 12 then
		PSTF_MakeEnemy(foe) PSTF_SetHp(foe, 1000, 1000)
	end
	if f < 16 or foe == -1 then return end
	if f > 2700 then return fail('timed out in case ' .. i) end
	for s = 0, 5 do
		local id = PSTF_PartyId(s)
		-- once: healing them again and again hides every HP change, and three such rounds are a stalemate
		if id and id ~= -1 and f == 16 then PSTF_SetHp(id, 900, 900) end
	end
	local cur = PSTF_TbcCurrent()
	local c = cases[i]
	if inturn then
		local on, casts, thrown, lost, last = PSTF_AiMissiles()
		if c.kill and not killed and thrown - before >= 2 then
			killed, at_kill = true, thrown
			victim = PSTF_PartyId(1)
			PSTF_StatusFxApply(victim, 13, 0, 4, 0)  -- the kill effect
		end
		if killed and thrown > at_kill and last ~= victim then others = others + thrown - at_kill end
		if killed then at_kill = thrown end
		if cur == foe then return end
		inturn = false
		local _, raw = PSTF_MultiLeft(foe)
		PSTF_Note(string.format('ai_missiles: %s: %d cast, %d more thrown, %d left over', c.name, PSTF_Casts(foe) - casts0, thrown - before, raw))
		if PSTF_Casts(foe) - casts0 ~= 1 then return fail(c.name .. ': not cast once') end
		if thrown - before ~= (c.on == 1 and c.extra or 0) then return fail(c.name .. ': wrong number thrown') end
		if c.on == 1 and raw ~= 0 then return fail(c.name .. ': missiles left over after the turn') end
		if PSTF_Cursor() == 20 then return fail(c.name .. ': the player got the target cursor') end
		if c.kill and (not killed or others ~= 2) then return fail('after the target died, ' .. others .. ' flew at somebody else, not 2') end
		i = i + 1
		if i > #cases then PSTF_Note('ai_missiles: ok') pstfTestTick = nil end
		return
	end
	if cur == foe then
		if was ~= foe then at = f end
		was = cur
		if f == at then  -- before its own attack takes the action
			PSTF_AiMissiles(c.on)
			_, _, before = PSTF_AiMissiles()
			casts0, inturn = PSTF_Casts(foe), true
			PSTF_EvalAs(foe, string.format('SpellNoDec(%s,%d)', c.kill and 'Player2' or 'Player1', c.spell), 1)
		end
		return
	end
	was = cur
	if cur ~= -1 and f % 10 == 0 then PSTF_EndTurn() end
end
