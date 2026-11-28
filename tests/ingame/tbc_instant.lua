-- SPDX-License-Identifier: GPL-2.0-or-later
-- G12 / S122 (docs/TBC_COVERAGE_PLAN.md): an AI response "X; Attack(Player1)" with X an instant or cosmetic action
-- attacks in the same turn, as in real time (X takes no time there). Hive save 000000126: thug 0x180018 turns hostile;
-- at the start of each of its turns it jumps next to the protagonist and gets X then Attack(Player1). ok = in every one
-- of those turns the Attack is what took its action (PSTF_TbcCurrent 7th value), never X (swings are noted only: a
-- swing can miss its reach). A turn the engine took for something else (knocked down by a Trip, a morale Panic 24) is
-- tried again. Engine fact (2026-11-28): queued instants resolve inside ProcessPendingTriggers
-- (CGameSprite::ResolveInstants loops DoAction while the action is instant), so X is never the current action when the
-- economy looks, even after a timed lead action (pstfInstantLead, default SmallWait(2)); [tbc] instant_free=0 passes
-- too. The class table is guarded at unit level (test_tbc.cpp "tbc economy table").
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_instant.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_instant: ok|TEST FAIL' -Close -Timeout 1000
local H = 0x180018
local lead = pstfInstantLead or 'SmallWait(2)'  -- a timed action first: the instant becomes current when it ends
local tno = PSTF_PartyId(0)
local X = {  -- text, ACTION.IDS id
	{'SetNumTimesTalkedTo(0)', 166},
	{'Shout(99)', 106},
	{'SinisterPoof("ef01tprt",[0.0],1)', 444},  -- the point is filled in below (at its feet)
	{'SetGlobalTimerRandom("PSTF_G12","GLOBAL",1,2)', 377},
	{'MoraleInc(Myself,0)', 103},
	{'SavePlace()', 448},
	{'KillFloatMessage(Myself)', 429},
	{'PlaySoundNotRanged("AMB_D01")', 457},
	{'ForceFacing(Myself,0)', 443},
	{'RandomFace()', 415},
}
local frames, cur, k, swung, took, turnAt, retries = 0, -1, 0, 0, 0, 0, 0
local function note(t) PSTF_Note('tbc_instant: ' .. t) end
local function fail(t) PSTF_Note('TEST FAIL: tbc_instant: ' .. t) pstfTestTick = nil end
function pstfTestTick()
	frames = frames + 1
	if frames == 5 then PSTF_MakeEnemy(H) end
	local _, _, h = PSTF_SpritePos(H, 1)
	if h and h > 0 and h < 60 then PSTF_SetHp(H, 200, 200) end
	local _, _, th = PSTF_SpritePos(tno, 1)
	if th and th > 0 and th < 40 then PSTF_SetHp(tno, 80) end
	local id = PSTF_TbcCurrent()
	if id == H and k > 0 then
		local _, s = PSTF_TbcAttacks()
		if s and s > swung then swung = s end
		local _, _, _, used, _, _, act = PSTF_TbcCurrent()
		if used and took == 0 then took = act end
	end
	if id ~= cur then
		if cur == H and k > 0 then
			local t, xid = X[k][1], X[k][2]
			note(string.format('%s; Attack(Player1): action taken by %d, swung %d', t, took, swung))
			if took == xid then return fail(t .. ' took the turn (action ' .. took .. '), not the Attack after it (combat.log ACTION)')
			elseif took ~= 3 and retries < 25 then
				-- the engine spent the turn otherwise: standing up after a Trip (0), a morale Panic (24): try this X again
				retries = retries + 1
				note(t .. ': its turn went to action ' .. took .. ' (knocked down / panic), again next turn')
				k = k - 1
			elseif took ~= 3 then return fail(t .. ': the Attack never took the action (' .. took .. ')')
			elseif k == #X then note('ok') pstfTestTick = nil return end
		end
		cur, turnAt = id, frames
		if id == H and k < #X then
			k, swung, took = k + 1, 0, 0
			local x, y = PSTF_SpritePos(tno, 1)
			PSTF_EvalAs(H, 'JumpToPoint([' .. math.floor(x + 30) .. '.' .. math.floor(y + 10) .. '])', 1)
			local act = X[k][1]:gsub('%[0%.0%]', '[' .. math.floor(x + 30) .. '.' .. math.floor(y + 10) .. ']')
			X[k][1] = act
			if lead ~= '' then PSTF_EvalAs(H, lead) end
			PSTF_EvalAs(H, act)
			PSTF_EvalAs(H, 'Attack(Player1)')
			note('turn ' .. k .. ' queued: ' .. lead .. '; ' .. act .. '; Attack(Player1) -> queue [' .. tostring(PSTF_Queue(H, 1)) .. ']')
		end
	end
	if frames > 24000 then return fail('timeout after ' .. k .. ' of ' .. #X .. ' turns') end
end
