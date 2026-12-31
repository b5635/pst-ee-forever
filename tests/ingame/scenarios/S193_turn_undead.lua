-- scenario: save=000700013 env=PSTF_FEEDBACK_LOG=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S193 ([tbc] turn_undead): a priest from the character maker (the druid's look) joins in the Mortuary (AR0202, walkthrough save 700013), three zombie
-- workers turn hostile round her. Raised to level 5 she turns level 1 undead whatever the roll. In her first turn:
--   1. she has the button, the Nameless One does not; all three are in reach;
--   1b. the real mouse on the button shows its area with a ring under all three (PSTF_SpellArea), and nothing once it is off again;
--   2. it uses her action, and a second try in the same turn is refused;
--   3. its sound (ACT_06) is heard;
--   4. all three are turned, none is immune; a turned one swings at nobody for 5 rounds (one per level) and does not run for ever.
-- Run (the character maker needs [mp] enabled):  tools\with_ini.ps1 -Set 'mp.enabled=1' -Run { tools\scenario.ps1 -Id S193 }
-- Toggle check: with 'tbc.turn_undead=0' as well it must fail ("no Turn Undead"). S193b: Fall-From-Grace has none.
-- S193c: an evil priest of level 8 controls them; S193d: a good one destroys them.
local zombies = {0x30003, 0x40004, 0x50005}
local priest, asked, turnedAt, turnedRound, before = -1, nil, nil, nil, nil
local logged, sounds = {}, nil
S.maxFrames = 9000
local function counts(id)
	local may, near, n = PSTF_TurnUndead(id)
	local t = {}
	for v in n:gmatch('%d+') do t[#t + 1] = tonumber(v) end
	return may, near, {tries = t[1], turned = t[2], destroyed = t[3], immune = t[4]}
end
local function panics(id) return math.floor((PSTF_State(id, 1) or 0) / 4) % 2 == 1 end
S.steps[3] = function()
	if not PSTF_TurnUndead then return S.fail('no Turn Undead in this build') end
	if game and game:GetPartyAI() then game:ToggleAI() end
	local why = PSTF_CgCreate('druid', 4, 12, 'Vell', 3, 3, 3, 3, 9, 0)  -- one of the added heroes, with that hero's face
	if why ~= '' then return S.fail('the character maker refused her: ' .. why) end
	asked = S.frame
end
local function meet()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	PSTF_EvalAs(priest, 'ChangeStat(Myself,LEVEL,5,SET)', 1)
	S.afterMeet = S.frame + 25
end
S.tick = function(frame, cur)
	if priest == -1 then
		if not asked then return end
		local last, id = PSTF_CgState()
		if last == 'joined' and S.isParty(id) then priest = id return meet() end
		if frame - asked > 300 then return S.fail('the priest did not join: ' .. tostring(last)) end
		return
	end
	if frame == S.afterMeet - 15 then
		S.near(priest, 30, 30)
		for i, z in ipairs(zombies) do PSTF_SetHp(z, 300, 300) S.near(z, 50 + 30 * i, -30 + 30 * i) end
	end
	if frame == S.afterMeet then for _, z in ipairs(zombies) do PSTF_MakeEnemy(z) end end
	if frame <= S.afterMeet then return end
	local changed = S.trackTurns(cur, frame)
	if cur == -1 then
		if turnedAt then return S.finish('the fight ended after the turning') end
		if frame - S.afterMeet > 300 then return S.fail('no fight') end
		return
	end
	local _, round, _, used = PSTF_TbcCurrent()
	if changed then
		for _, z in ipairs(zombies) do
			local last = S.lastTurn(z)
			if turnedAt and last and not last.logged then
				last.logged = true
				S.note(string.format('zombie %s: %s, panics %s', S.hx(z), S.turnText(last), tostring(panics(z))))
				if logged[z] and last.round < logged[z] + 5 and last.swings > 0 then S.issue('turned zombie ' .. S.hx(z) .. ' still swings') end
			end
		end
	end
	if cur == priest and not turnedAt then
		if changed then S.at = frame + 10 return end
		if frame < S.at then return end
		local may, near
		may, near, before = counts(priest)
		if may ~= 1 then return S.fail('no Turn Undead for a priest from the character maker') end
		if counts(S.tno()) ~= 0 then S.issue('the Nameless One may turn undead') end
		if near ~= #zombies then S.issue(near .. ' undead in reach, not ' .. #zombies) end
		if used == 1 or used == true then return S.fail('her action was used before she did anything') end
		-- the mouse on the button, then off it
		if not S.hover then
			for k = 1, 40 do
				local e = pstfBarEntry(k)
				if e and e.id == 'turn' then
					local x, y, w, h = Infinity_GetArea('pstfBarHit' .. k)
					S.hover = frame
					PSTF_Input(string.format('move %d %d', x + math.floor(w / 2), y + math.floor(h / 2)))
				end
			end
			if not S.hover then return S.fail('no Turn Undead button on the bar') end
			return
		end
		if frame < S.hover + 6 then return end  -- soon: the real mouse takes over again
		if not S.hoverSeen then
			local on, what, area, takes = PSTF_SpellArea()
			S.note(string.format('hover: %s %s, %s, takes %s', tostring(on), tostring(what), tostring(area), tostring(takes)))
			local _, n = takes:gsub('%x+', '')
			if on ~= 1 or what ~= 'Turn Undead' or n ~= #zombies then S.issue('the hovered button does not show its area and the three it may turn') end
			if PSTF_LightShot then PSTF_LightShot('pst_forever\\logs\\turn_hover.bmp', 1) end
			S.hoverSeen = frame
			return
		end
		if frame == S.hoverSeen + 3 then PSTF_Input('move 500 200') end
		if frame < S.hoverSeen + 25 then return end
		if PSTF_SpellArea() == 1 then S.issue('the area stays after the mouse left the button') end
		if PSTF_LightTrace then PSTF_LightTrace('SHAIR') end  -- the log names each draw of the picture on the turned ones
		sounds = S.sounds()
		if not PSTF_Maneuver('turn') then return S.fail('Turn Undead was refused with her action left') end
		if PSTF_Maneuver('turn') then S.issue('a second Turn Undead in the same turn') end
		turnedAt, turnedRound = frame, round
		S.turns = {}  -- turns from before it count for nothing
	elseif cur == priest and frame == turnedAt + 5 then
		if not (used == 1 or used == true) then S.issue('Turn Undead did not use her action') end
	elseif turnedAt and frame == turnedAt + 40 then
		S.heard('Turn Undead', sounds, 'ACT_06')
		local _, _, now = counts(priest)
		local _, _, _, text = PSTF_TurnUndead(priest)
		S.note('last attempt: ' .. text)
		local turned, destroyed, immune = now.turned - before.turned, now.destroyed - before.destroyed, now.immune - before.immune
		S.note(string.format('%d turned, %d destroyed, %d immune', turned, destroyed, immune))
		if now.tries ~= before.tries + 1 then S.issue('counted ' .. (now.tries - before.tries) .. ' attempts, not 1') end
		if turned ~= #zombies then S.issue('not all of them are turned') end
		if immune > 0 then S.issue(immune .. ' zombie(s) immune') end
		for _, z in ipairs(zombies) do if panics(z) then logged[z] = turnedRound end end
	elseif S.isParty(cur) and (not turnedAt or frame > turnedAt + 60) and frame % 30 == 0 then PSTF_EndTurn() end
	if turnedAt and round >= turnedRound + 9 then
		for _, z in ipairs(zombies) do if logged[z] and panics(z) then S.issue('zombie ' .. S.hx(z) .. ' still runs 9 rounds later') end end
		return S.finish('9 rounds after Turn Undead')
	end
end
