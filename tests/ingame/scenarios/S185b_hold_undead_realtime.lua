-- scenario: save=000700013 env=PSTF_FEEDBACK_LOG=1,PSTF_TBC_NOFIGHT=1 timeout=800
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S185b: the real-time A/B of S185 (no turn-based fight). The same three zombies (hostile, 250 px off), the Nameless One (made a
-- mage, level 20) casts Hold Undead at the nearest (again, up to 6 times, until one is held: probability bands); then the seconds each held zombie keeps the hold (op109).
local zombies = {0x30003, 0x40004, 0x50005}
S.maxFrames = 9000
local tno, castAt, from, to = nil, nil, {}, {}
-- held = its op109 (paralysis) effect; in real time the spell shows no status icon
local function held(id) return (';' .. tostring(PSTF_StatusFxEffects(id))):find(';109:', 1, true) ~= nil end
S.steps[3] = function()
	tno = S.tno()
	PSTF_EvalAs(tno, 'SetNamelessClass(MAGE)', 1)
	for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do PSTF_EvalAs(tno, 'ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
S.steps[8] = function() for i, z in ipairs(zombies) do PSTF_SetHp(z, 300, 300) S.near(z, 250 + 30 * i, -30 + 30 * i) end end
-- hostile (Hold Undead takes the caster's enemies) but 250 px off: in real time they would hit him while he casts
S.steps[28] = function() for _, z in ipairs(zombies) do PSTF_MakeEnemy(z) end end
local casts = 0
local function castNow()
	casts = casts + 1
	castAt = S.frame
	local name = select(5, PSTF_Side(zombies[1], 1)) or ''
	PSTF_EvalAs(tno, 'SpellNoDec("' .. name .. '",2307)', 1)
	S.note('cast ' .. casts .. ' at ' .. name)
end
S.steps[30] = castNow
S.tick = function(frame)
	if not castAt then return end
	if frame - castAt == 60 then for _, z in ipairs(zombies) do S.note(string.format('zombie %s effects 60 ticks after cast %d: %s', S.hx(z), casts, tostring(PSTF_StatusFxEffects(z)))) end end
	if not next(from) and frame - castAt == 200 then  -- its effects have probability bands: nobody held, cast again
		if casts >= 6 then return S.finish('nobody held in 6 casts') end
		castNow()
	end
	for _, z in ipairs(zombies) do
		if held(z) and not from[z] then from[z] = frame end
		if from[z] and not to[z] and not held(z) then
			to[z] = frame
			S.note(string.format('zombie %s held %.1f s in real time', S.hx(z), (to[z] - from[z]) / 15))
		end
	end
	if frame - castAt > 7500 then
		for _, z in ipairs(zombies) do if from[z] and not to[z] then S.note(string.format('zombie %s still held after %.0f s', S.hx(z), (frame - from[z]) / 15)) end end
		return S.finish('real-time Hold Undead')
	end
	local any, open = false, false
	for _, z in ipairs(zombies) do if from[z] then any = true if not to[z] then open = true end end end
	if any and not open then return S.finish('real-time Hold Undead') end
end
