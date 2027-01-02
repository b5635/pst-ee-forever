-- SPDX-License-Identifier: GPL-2.0-or-later
-- Look at the weapon actions' hit effects (src/modules/tbc/strike_fx.h): each plays on the Nameless One, struck by the second party member,
-- with shots at a few moments. Actions with a save play twice: full, then the half-size hit effect of a save that held.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\strike_look.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'strike_look: ok|TEST FAIL' -Close -Timeout 240
-- Shots: pst_forever/logs/strike_<action>_<k>.bmp and strike_<action>_saved_<k>.bmp.
local ACTS = {'cleave', 'lacerate', 'mighty', 'concussive', 'sunder', 'flare', 'fireblast', 'chomp', 'rend', 'precise', 'flurry', 'steady', 'piercing'}
local SAVES = {lacerate = true, concussive = true, sunder = true, flare = true, fireblast = true}
local SHOTS = {2, 5, 10, 20}  -- ticks after the hit
local n, step, t0, tno, from, saved = 0, 1, 0, -1, -1, false
function pstfTestTick()
	n = n + 1
	if n == 3 then
		tno, from = PSTF_PartyId(0), PSTF_PartyId(1)
		PSTF_CenterOn(tno)
		t0 = n + 20
		return
	end
	if tno == -1 or n < t0 then return end
	local act = ACTS[step]
	if not act then PSTF_Note('strike_look: ok') pstfTestTick = nil return end
	local t = n - t0
	local tag = saved and ' (saved)' or ''
	if t == 0 then
		PSTF_CenterOn(tno)
		local ok, other, kept = PSTF_StrikeFx(act, tno, from, saved and 1 or 0)
		if ok ~= 1 then PSTF_Note('TEST FAIL: no effect for ' .. act .. tag) pstfTestTick = nil return end
		if kept ~= (saved and 1 or 0) then PSTF_Note('TEST FAIL: ' .. act .. tag .. ' kept saved=' .. tostring(kept)) pstfTestTick = nil return end
		if (act == 'lacerate' or act == 'rend') and other ~= 1 then PSTF_Note('strike_look: ' .. act .. tag .. ' threw no blood: are the blood effects on?') end
		if (act == 'flare' or act == 'fireblast') and other ~= 1 then PSTF_Note('strike_look: ' .. act .. tag .. ' showed no fire: are the damage effects on?') end
	end
	for k, s in ipairs(SHOTS) do
		if t == s then PSTF_LightShot('pst_forever/logs/strike_' .. act .. (saved and '_saved' or '') .. '_' .. k .. '.bmp', 1) end
	end
	if t == 45 then
		if not saved and SAVES[act] then saved, t0 = true, n + 30
		else step, t0, saved = step + 1, n + 30, false end
	end
end
