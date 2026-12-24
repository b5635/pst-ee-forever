-- SPDX-License-Identifier: GPL-2.0-or-later
-- [sound] container_sounds (src/modules/sound/container_sounds.cpp): the Nameless One opens and closes the containers near him by a click.
-- On: an open sound (PFCS*.WAV) plays for each one that opens, and the close sound that goes with it where its type has one (bag, chest,
-- drawer, spellbook, barrel, crate: at least one must be near, `CLOSE`). Off: the panels open in silence.
-- The same script checks both, going by PSTF_ContainerSounds():
--   tools\launch.ps1 -Save 000700070 -Lua tests\ingame\container_sounds.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--     -Until 'container_sounds: ok|TEST FAIL' -Close -Timeout 120
--   the same inside tools\with_ini.ps1 -Set 'sound.container_sounds=0' -Run { .. }
local OPEN = { PFCS01 = 1, PFCS03 = 1, PFCS05 = 1, PFCS06 = 1, PFCS07 = 1, PFCS08 = 1, PFCS10 = 1, PFCS11 = 1 }
local CLOSE = { PFCS01 = 'PFCS02', PFCS03 = 'PFCS04', PFCS08 = 'PFCS09', PFCS11 = 'PFCS12' }
local MAX = 8
local on, removed, foreign = PSTF_ContainerSounds()
local t, at, step, i, over = 0, 0, 'list', 0, false
local boxes, heard, opened, opens, closes, want = {}, {}, 0, 0, 0, nil
local function say(s) PSTF_Note('container_sounds: ' .. s) end
local function fail(s) if not over then over = true PSTF_Note('TEST FAIL container_sounds: ' .. s) end end
local function to(s) step, at = s, t end
local function panel() return Infinity_IsMenuOnStack('WORLD_CONTAINER') end
local function listen()
	for n = 1, 12 do
		local res = string.format('PFCS%02d', n)
		if PSTF_SoundCopies(res) > 0 then heard[res] = true end
	end
end
local function names() local s = {} for k in pairs(heard) do s[#s + 1] = k end table.sort(s) return #s > 0 and table.concat(s, ' ') or 'nothing' end
local function any(open) for k in pairs(heard) do if (OPEN[k] == 1) == open then return true end end return false end

function pstfDlgTest()
	if over then return end
	t = t + 1
	listen()
	if step == 'list' and t > 60 then
		say('on ' .. on .. ', old table taken out ' .. removed .. ', foreign table ' .. foreign)
		if foreign ~= 0 then return fail('override\\CONTAINR.2DA is not ours') end
		for id, kind, locked, x, y, name in PSTF_Locks(PSTF_PartyId(0), 4000):gmatch('(%-?%d+):(%a+):(%d+):%-?%d+:(%-?%d+),(%-?%d+):([^;]*)') do
			if kind == 'box' and locked == '0' and #boxes < MAX then boxes[#boxes + 1] = { id = tonumber(id), x = tonumber(x), y = tonumber(y), name = name } end
		end
		if #boxes == 0 then return fail('no unlocked container near: ' .. PSTF_Locks(PSTF_PartyId(0), 4000)) end
		to('next')
	elseif step == 'next' and t - at > 40 then
		i = i + 1
		local b = boxes[i]
		if not b then
			say(string.format('%d of %d opened, %d with an open sound, %d with a close sound', opened, #boxes, opens, closes))
			if opened == 0 then return fail('no container opened') end
			if on == 1 and opens ~= opened then return fail('a container opened without a sound') end
			if on == 1 and closes == 0 then return fail('no container with a close sound near') end
			if on == 0 and opens + closes > 0 then return fail('a sound with the switch off') end
			over = true
			return say('ok')
		end
		PSTF_EvalAs(PSTF_PartyId(0), string.format('JumpToPoint([%d.%d])', b.x, b.y), 1)
		to('click')
	elseif step == 'click' and t - at > 60 then
		heard = {}
		PSTF_ClickObject(boxes[i].id, boxes[i].x, boxes[i].y)
		to('open')
	elseif step == 'open' then
		if panel() and t - at > 5 then opened = opened + 1 to('opened')
		elseif t - at > 500 then say(boxes[i].name .. ' did not open') to('next') end
	elseif step == 'opened' and t - at > 60 then
		boxes[i].open = names()
		if any(true) then opens = opens + 1 end
		want = nil
		for k in pairs(heard) do want = CLOSE[k] or want end
		heard = {}
		PSTF_Input('key escape')
		to('close')
	elseif step == 'close' and t - at > 60 then
		if panel() then return fail('the panel of ' .. boxes[i].name .. ' stays open') end
		if any(false) then closes = closes + 1 end
		if want and not heard[want] then return fail(boxes[i].name .. ' closes without ' .. want) end
		say(boxes[i].name .. ': opening plays ' .. boxes[i].open .. ', closing ' .. names())
		to('next')
	end
end
