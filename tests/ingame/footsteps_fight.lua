-- SPDX-License-Identifier: GPL-2.0-or-later
-- Are footsteps heard in a turn-based fight? The Nameless One walks the same way before the fight and on his own turns in it; counts
-- the step sounds the mixer really plays. The engine's Baldur.lua 'Game Options'/'Disable Foot Steps During Combat' (1 unless set)
-- silences everybody while the area's battle counter is above 0 (CGameSprite::AIUpdateWalk, game +0xB9FC).
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\footsteps_fight.lua -Env @{PSTF_TEST_TICK='1'} -Until 'footsteps_fight: ok|TEST FAIL' -Timeout 90
-- Prefix `pstfStepsOpt = 0` (or 1) sets it live through the options panel's PSTF_OptSet instead.
-- A/B: the same inside tools\with_option.ps1 -Set 'Game Options/Disable Foot Steps During Combat=0' (or =1) -Run { .. }
local n, me, x0, y0, step, at, was, side = 0, -1, 0, 0, 'before', 0, {}, 1
local names, res = {}, {before = {0, 0, 0}, fight = {0, 0, 0}}  -- walks, looks on a path, steps heard
for f in ('SWDGTA'):gmatch('.') do for i = 1, 6 do names[#names + 1] = 'PFS' .. f .. i end end
local walking, mine = false, {}
local function hear(r)
	for _, s in ipairs(names) do
		local k = PSTF_SoundCopies(s)
		if r and k > (was[s] or 0) then r[3] = r[3] + k - (was[s] or 0) end
		was[s] = k
	end
end
local function send()
	for _, d in ipairs({{150 * side, 0}, {-150 * side, 0}, {0, 110 * side}, {0, -110 * side}}) do
		local x, y = PSTF_SpritePos(me, 1)
		local _, ok = PSTF_WalkCost(x + d[1], y + d[2])
		if ok == 1 then
			side = -side
			PSTF_EvalAs(me, string.format('MoveToPoint([%d.%d])', math.floor(x + d[1]), math.floor(y + d[2])), 1)
			walking, at = true, n
			return true
		end
	end
end
local function finish()
	pstfTestTick = nil
	local b, f = res.before, res.fight
	PSTF_Note(string.format('footsteps_fight: before the fight %d walks, %d looks, %d steps heard; in it %d walks, %d looks, %d steps heard',
		b[1], b[2], b[3], f[1], f[2], f[3]))
	if b[3] < 3 or b[2] < 20 or f[2] < 20 then return PSTF_Note('TEST FAIL: footsteps_fight: too little walking or no steps before the fight: proves nothing') end
	if f[3] < 3 then return PSTF_Note('TEST FAIL: footsteps_fight: silent in the fight') end
	PSTF_Note('footsteps_fight: ok')
end
local turn = -1
function pstfTestTick()
	n = n + 1
	if n == 2 then
		if pstfStepsOpt then PSTF_Note('footsteps_fight: option set live: ' .. tostring(PSTF_OptSet('lua:Game Options/Disable Foot Steps During Combat', pstfStepsOpt))) end
		me = PSTF_PartyId(0)
		PSTF_SharedTurns(0) PSTF_Swarm(0) PSTF_AttackEndsTurn(0)
		x0, y0 = PSTF_SpritePos(me, 1)
		for i = 0, 8 do local p = PSTF_PartyId(i) if p and p > 0 then mine[p] = true end end
	end
	if n < 30 then return end
	if n > 2400 then return finish() end
	local cur = PSTF_TbcCurrent()
	local r = res[step]
	local ready = (step == 'before' and cur == -1) or (step == 'fight' and cur == me)
	hear(walking and r or nil)
	if walking then
		local _, _, _, _, _, path = PSTF_SpritePos(me, 1)
		if path == 1 then r[2] = r[2] + 1 end
		if n - at > 10 and path ~= 1 or n - at > 90 then
			walking, r[1] = false, r[1] + 1
			if step == 'before' and r[1] == 3 then
				step = 'fight'
				PSTF_EvalAs(me, string.format('CreateCreature("RAT",[%d.%d],0)', math.floor(x0 + 300), math.floor(y0 - 60)), 1)
			elseif step == 'fight' then
				if r[1] >= 3 then return finish() end
				PSTF_EndTurn()
			end
		end
		return
	end
	if step == 'fight' and n % 10 == 0 then for p in pairs(mine) do PSTF_SetHp(p, 400, 400) end end
	if cur ~= turn then turn, at = cur, n return end
	if ready and n - at > 15 then
		if not send() then return finish() end
	elseif mine[cur] and cur ~= me and n % 4 == 0 then PSTF_EndTurn() end
end
