-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for [sound] cast_chants (src/modules/sound/cast_chants.cpp, rules cast_chant.h).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\cast_chants.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'cast_chants: ok|TEST FAIL' -Close -Timeout 300
-- 1. a male creature (not a main character) casts Cloak of Warding (SPWI304, abjuration, casting time 3): chant PFCHMM02
--    starts with the cast and stops when the spell goes off, long before the 9 s file ends.
-- 2. the same creature casts Guardian Mantle (SPWI704, casting time 7) and is given another action mid-cast: the chant
--    stops at once (cut short / other action), not on its own.
-- 3. a female one gets PFCHFM02. The casters are spawned: a Starved Dog Mage (male), Vrischika (female).
-- 4. Dak'kon (a main character) casts: no chant; the rules also refuse Morte by script name and a creature with
--    casting lines of its own (PSTF_ChantFor).
-- 6. the creature is given casting lines of its own? not stageable here (no Ravel/Trias in the Hive): unit test.
-- 5. toggle check: PSTF_CastChants(0), the creature casts again: nothing plays.
-- with_ini.ps1 -Set 'sound.cast_chants=0' fails it at once (installed 0).
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function st()
	local on, inst, casts, played, failed, s1, s2, s3, s4, s5, g1, g2, g3, g4, g5, g6, playing, last = PSTF_CastChants(-1, 1)
	return {on = on, inst = inst, casts = casts, played = played, failed = failed, skip_main = s4, skip_own = s5, skip_gender = s3,
		went_off = g3, cut = g5 + g6, playing = playing, last = last, gone = g1, dead = g2}
end

local n, phase, t0 = 0, 'find', 0
local male, female, dak = -1, -1, -1
local spawn_before = {}
local base, start_tick

local function cast(id, bcs) PSTF_EvalAs(id, bcs, 1) end

function pstfTestTick()
	n = n + 1
	if phase == 'find' then
		if n < 5 then return end
		local s = st()
		if s.inst ~= 1 then return fail('cast chants not installed (sound.cast_chants=0 or the hooks did not match)') end
		for slot = 0, 7 do
			local id = PSTF_PartyId(slot)
			if id ~= -1 then
				local _, _, _, _, ref = PSTF_SpritePos(id, 1)
				if ref and Infinity_FetchString(ref):find('Dak') then dak = id end
			end
		end
		local c, why = PSTF_ChantFor('SPWI304', 37, 1, 5, 1, 'Morte')
		if c ~= '' or why ~= 'a main character' then return fail('Morte by script name: ' .. c .. ' / ' .. why) end
		c, why = PSTF_ChantFor('SPWI304', 37, 1, 5, 1, 'None', 1)
		if c ~= '' or why ~= 'it has casting lines of its own' then return fail('own casting lines: ' .. c .. ' / ' .. why) end
		c = PSTF_ChantFor('SPWI304', 37, 1, 5, 1, 'None', 0)
		if c ~= 'PFCHMM02' then return fail('a plain male caster: ' .. c) end
		-- our own casters beside the party: a Starved Dog Mage (SDMAGE.CRE, GENDER 1), then Vrischika (VRSCHKA, GENDER 2)
		spawn_before = {}
		for sid in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do spawn_before[sid] = true end
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("SDMAGE",[%d.%d],0)', x + 140, y - 50), 1)
		phase, t0 = 'spawn_m', n
	elseif phase == 'spawn_m' or phase == 'spawn_f' then
		if n < t0 + 10 then return end
		local got = -1
		for sid in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do
			if not spawn_before[sid] then got = tonumber(sid) end
			spawn_before[sid] = true
		end
		local want = phase == 'spawn_m' and 1 or 2
		local g
		for id, gg in PSTF_ChantCasters():gmatch('(%-?%d+):(%-?%d+):%d;') do if tonumber(id) == got then g = tonumber(gg) end end
		note(string.format('cast_chants: spawned %d (%s), gender %s', got, phase == 'spawn_m' and 'SDMAGE' or 'VRSCHKA', tostring(g)))
		if got == -1 then return fail('spawn failed') end
		if g ~= want then return fail('gender ' .. tostring(g) .. ', expected ' .. want .. ' (GENDER.IDS)') end
		PSTF_EvalAs(got, 'ChangeAIScript("",0)', 1)
		PSTF_EvalAs(got, 'ChangeStat(Myself,LEVEL,20,SET)')
		if phase == 'spawn_m' then
			male = got
			local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
			PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("VRSCHKA",[%d.%d],0)', x + 160, y + 60), 1)
			phase, t0 = 'spawn_f', n
		else
			female = got
			if dak ~= -1 then PSTF_EvalAs(dak, 'ChangeStat(Myself,LEVEL,20,SET)', 1) end
			note(string.format('cast_chants: male %d, female %d, Dak\'kon %d', male, female, dak))
			phase, t0 = 'cast1', n
		end
	elseif phase == 'cast1' then
		if n < t0 + 15 then return end
		base = st()
		cast(male, 'SpellNoDec(Myself,2304)')
		phase, t0 = 'wait1', n
	elseif phase == 'wait1' then
		local s = st()
		if not start_tick and s.played > base.played then
			start_tick = n
			note('cast_chants: started ' .. s.last .. ' after ' .. (n - t0) .. ' ticks')
			if not s.last:find('SPWI304 PFCHMM02', 1, true) then return fail('chant ' .. s.last .. ', expected SPWI304 PFCHMM02') end
			if s.playing < 1 then return fail('chant not playing right after it started') end
		end
		if start_tick and s.playing == 0 then
			local secs = (n - start_tick) / 15
			note(string.format('cast_chants: stopped after %.1f s, went off %d -> %d', secs, base.went_off, s.went_off))
			if s.went_off ~= base.went_off + 1 then return fail('the chant did not stop because the spell went off') end
			if secs > 5 then return fail('the chant ran on after the spell went off (' .. secs .. ' s)') end
			phase, t0, start_tick = 'cast2', n, nil
			return
		end
		if n > t0 + 200 then return fail('no chant / it never stopped (casts ' .. s.casts .. ', played ' .. s.played .. ', failed ' .. s.failed .. ')') end
	elseif phase == 'cast2' then
		if n < t0 + 30 then return end
		base = st()
		cast(male, 'SpellNoDec(Myself,2704)')
		phase, t0 = 'wait2', n
	elseif phase == 'wait2' then
		local s = st()
		if not start_tick and s.played > base.played then
			start_tick = n
			note('cast_chants: started ' .. s.last)
		end
		if start_tick and n == start_tick + 12 then
			if s.playing < 1 then return fail('the long cast\'s chant ended by itself before the interruption') end
			cast(male, 'NoAction()')  -- takes over the current action: the cast is cut
			note('cast_chants: cast interrupted')
		end
		if start_tick and n > start_tick + 12 and s.playing == 0 then
			note(string.format('cast_chants: stopped %d ticks after the interruption, cut %d -> %d, went off %d -> %d',
				n - start_tick - 12, base.cut, s.cut, base.went_off, s.went_off))
			if s.cut ~= base.cut + 1 then return fail('the chant did not stop as cut short') end
			if n - start_tick - 12 > 5 then return fail('the chant stopped late') end
			phase, t0, start_tick = female ~= -1 and 'cast3' or 'cast4', n, nil
			return
		end
		if n > t0 + 300 then return fail('no chant for the long cast, or it never stopped') end
	elseif phase == 'cast3' then
		if n < t0 + 30 then return end
		base = st()
		cast(female, 'SpellNoDec(Myself,2304)')
		phase, t0 = 'wait3', n
	elseif phase == 'wait3' then
		local s = st()
		if s.played > base.played then
			note('cast_chants: female ' .. s.last)
			if not s.last:find('PFCHFM02', 1, true) then return fail('female chant ' .. s.last .. ', expected PFCHFM02') end
			phase, t0 = 'cast4', n
			return
		end
		if n > t0 + 120 then return fail('the female creature cast no chant (skips: gender ' .. s.skip_gender .. ')') end
	elseif phase == 'cast4' then
		if n < t0 + 60 then return end
		base = st()
		if dak == -1 then phase, t0 = 'cast5', n return end
		cast(dak, 'SpellNoDec(Myself,2304)')
		phase, t0 = 'wait4', n
	elseif phase == 'wait4' then
		local s = st()
		if s.skip_main > base.skip_main then
			if s.played ~= base.played then return fail('Dak\'kon (a main character) chanted') end
			note('cast_chants: Dak\'kon is silent (a main character)')
			phase, t0 = 'cast5', n
			return
		end
		if n > t0 + 120 then return fail('Dak\'kon\'s cast was not seen (casts ' .. s.casts .. ')') end
	elseif phase == 'cast5' then
		if n < t0 + 60 then return end
		PSTF_CastChants(0)
		base = st()
		cast(male, 'SpellNoDec(Myself,2304)')
		phase, t0 = 'wait5', n
	elseif phase == 'wait5' then
		if n < t0 + 90 then return end
		local s = st()
		PSTF_CastChants(1)
		if s.played ~= base.played then return fail('a chant played with cast_chants off') end
		note('cast_chants: off = silent')
		note('cast_chants: ok')
		pstfTestTick = nil
	end
end
