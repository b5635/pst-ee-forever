-- scenario: save=000700130 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S60 (coverage plan G2/G3): a spawn on a global timer set mid-fight. AR0600: GlobalTimerExpired(0600_Dilg,AR0600) &
-- BitCheck(0600_Status,8) & BitCheck(4) -> OpenDoor(ar0600d4), Dilignc + HBDYGrd at 815,2863, BitClear 8, Wait(1),
-- CloseDoor. The party fights a Varg ~250 px from the door; mid-fight SetGlobalTimer 10 s + bits 8|4. Both appear
-- once and bit 8 is cleared, when real time has them (S60b: 36 ticks, not 150). Engine fact: in PST (ENGINE_MODE 3)
-- SetGlobalTimer stores real clock + 15 x s (CInfGame +0xCE14) but GlobalTimerExpired compares with the WORLD clock
-- (+0x7820, lin EvaluateStatusTrigger 0x4040): it fires at once when world > real (this save), never while world <
-- real + the delay. Only RealGlobalTimerExpired (0x40B6) reads the real clock.
local setAt
local function jump()
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then PSTF_EvalAs(p, string.format('JumpToPoint([%d.%d])', 1040 + 40 * i, 2900 + 20 * i), 1) end
	end
end
S.steps[8] = function()
	jump()
	for _, n in ipairs({'Dilignc', 'HBDYGrd'}) do  -- the save has them: !Exists("Dilignc") must hold
		for k = 1, 4 do
			local id = S.find(n)
			if id == -1 then break end
			S.note('destroying the save copy of ' .. n .. ' ' .. S.hx(id))
			PSTF_EvalAs(id, 'DestroySelf()', 1)
			break
		end
	end
end
S.varSpawn{count = 2, foeCre = 'Varg', foeAt = {60, 50}, watch = 900,
	set = function()
		-- the timer first: an expired old 0600_Dilg with the bits already set would spawn at once
		PSTF_EvalAs(S.runner(), 'SetGlobalTimer("0600_Dilg","AR0600",10)')
		S.bitsDue = S.frame + 4
	end,
	check = function(sp)
		if S.bitSet('0600_Status', 'AR0600', 8) then S.issue('0600_Status bit 8 still set') end
		S.note(string.format('clocks since the timer: world %d, real %d ticks', PSTF_Clocks() - setAt[1], select(2, PSTF_Clocks()) - setAt[2]))
	end}
local inner = S.tick
local seen
S.tick = function(frame, cur, started)
	if S.bitsDue and frame >= S.bitsDue then
		S.bitsDue = nil
		local left = S.globalTimer('0600_Dilg', 'AR0600')
		local v = S.globalValue('0600_Status', 'AR0600') or 0
		local nv = v
		if math.floor(v / 8) % 2 == 0 then nv = nv + 8 end
		if math.floor(v / 4) % 2 == 0 then nv = nv + 4 end
		S.note(string.format('timer %s s left; 0600_Status %d -> %d; Dilignc exists: %s', tostring(left), v, nv, tostring(S.find('Dilignc') ~= -1)))
		PSTF_EvalAs(S.runner(), string.format('SetGlobal("0600_Status","AR0600",%d)', nv))
		local w, r = PSTF_Clocks()
		setAt = {w, r}
	end
	if setAt and not seen and S.find('Dilignc') ~= -1 then
		seen = true
		local w, r = PSTF_Clocks()
		S.note(string.format('Dilignc appeared %d world / %d real ticks after the timer was set (real time S60b: 36)', w - setAt[1], r - setAt[2]))
		S.note(string.format('clocks now: world %d, real %d', w, r))
		-- the area script's next pass after the timer action ran on the runner: within the nominal 10 s at most
		if r - setAt[2] > 150 then S.issue('Dilignc appeared ' .. (r - setAt[2]) .. ' real ticks after the bits (real time: 36)') end
	end
	return inner(frame, cur, started)
end
