-- SPDX-License-Identifier: GPL-2.0-or-later
-- The hover chance to hit is the engine's own (combat.h HitNeeds: CGameSprite::Hit run dry with a forced d20).
--   1. Asking changes nothing: same HP, feedback count and swing count before and after 50 questions.
--   2. Luck (op 22) moves the answer, THAC0 - AC does not see it.
--   3. In a real fight at least 12 swings by 3 attackers or more agree with the dry run made right before them, 0 wrong.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_hit.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'}
--      -Until 'tbc_hit: ok|TEST FAIL' -Close -Timeout 400
-- Toggle check: with_ini.ps1 -Set 'tbc.hover_engine_hits=0' fails it at once (natural 0: the dry run is not installed).
local thugs = {0x180018, 0x140014, 0x1C001C}
local f, tno, n0 = 0, PSTF_PartyId(0), nil
local who, kinds = {}, 0
local function fail(m) PSTF_Note('TEST FAIL: tbc_hit: ' .. m) pstfTestTick = nil end
function pstfTestTick()
	f = f + 1
	if f == 10 then
		local _, _, hp = PSTF_SpritePos(thugs[2], 1)
		local n, pct, plain, checks = PSTF_HitNeeds(tno, thugs[2])
		if n < 1 or n > 20 then return fail('no answer from the engine: ' .. tostring(n)) end
		for _ = 1, 50 do
			if PSTF_HitNeeds(tno, thugs[2]) ~= n then return fail('the answer changes by asking') end
		end
		local _, _, hp2 = PSTF_SpritePos(thugs[2], 1)
		local _, _, _, checks2 = PSTF_HitNeeds(tno, thugs[2])
		if hp2 ~= hp or checks2 ~= checks then return fail('asking hurt the target or counted as a swing') end
		n0 = n
		PSTF_Note(string.format('tbc_hit: natural %d+, %d%%, THAC0 - AC %d%%', n, pct, plain))
		PSTF_StatusFxApply(tno, 22, -3, 0, 60)
	elseif f == 30 then
		local n = PSTF_HitNeeds(tno, thugs[2])
		PSTF_Note(string.format('tbc_hit: with luck -3: natural %d+ (was %d+)', n, n0))
		if n ~= math.min(20, n0 + 3) then return fail('luck -3 did not make it 3 harder') end
		for _, t in ipairs(thugs) do PSTF_MakeEnemy(t) end
	end
	if f <= 30 then return end
	for _, t in ipairs(thugs) do
		local _, _, h = PSTF_SpritePos(t, 1)
		if h and h > 0 and h < 40 then PSTF_SetHp(t, 80) end
	end
	local cur, _, _, _, acting = PSTF_TbcCurrent()
	if f % 60 == 0 and cur ~= -1 then
		if not who[cur] then who[cur] = true kinds = kinds + 1 end
		local _, _, _, checks, wrong = PSTF_HitNeeds(cur, thugs[2])
		if wrong > 0 then return fail(wrong .. ' of ' .. checks .. ' swings did not agree with the dry run (HITCHK lines)') end
		if checks >= 12 and kinds >= 3 then
			PSTF_Note(string.format('tbc_hit: ok, %d swings, 0 wrong', checks))
			pstfTestTick = nil
		end
	end
end
