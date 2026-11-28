-- SPDX-License-Identifier: GPL-2.0-or-later
-- "Fully revoiced" Short: talk to the creatures named in the prefix table, each line voiced by PST Revoiced.
-- record_revoiced.ps1 puts in front of this file:
--   pstfTalkers = {{'Dhall', {'who are you'}, 4}, {'Morte'}}   -- shown name, reply patterns tried per line, lines
-- For each: the view centres on it, it starts its own dialogue with the Protagonist (as a click on it does), each
-- voiced line plays out on channel 7, then a reply is clicked (the first matching pattern of that line, else the
-- first reply), and after the last line the last reply (usually the farewell).
-- Env PSTF_DLG_TEST=1 (pstfDlgTest runs every main-loop iteration, in dialogue too), PSTF_TBC_NOFIGHT=1.
-- Waits 15 s first (launch overlays). Notes 'short_talk: NAME talks', 'NAME line N: "reply"'; ends 'short_talk: done'.
local WAIT = 15000
local talkers = pstfTalkers or {}
local t0, phase, t, lines, closed, who = nil, 'wait', 0, 0, nil, nil
local talker = 1
local function now() return Infinity_GetClockTicks() end
local function go(p) phase, t = p, now() end
local function note(s) PSTF_Note('short_talk: ' .. s) end
local function find(name)
	local id = PSTF_FindActor(name, 1)
	if id ~= -1 then return id end
	for sid, ref in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),(%-?%d+);') do
		local r = tonumber(ref)
		if r and r >= 0 and Infinity_FetchString(r) == name then return tonumber(sid) end
	end
	return -1
end
local function replies()
	local out = {}
	for _, v in ipairs(dialogTable or {}) do
		if v.marker ~= nil and not v.pstfRoll then out[#out + 1] = v end
	end
	return out
end
local function pick(pats, last)
	local rs = replies()
	if #rs == 0 then return nil end
	if last then return rs[#rs] end
	for _, p in ipairs(pats or {}) do
		for _, v in ipairs(rs) do
			if tostring(v.text or ''):lower():find(p, 1, true) then return v end
		end
	end
	return rs[1]
end

function pstfDlgTest()
	local ms = now() - t
	if not t0 then t0 = now() go('wait') return end
	if phase == 'wait' then
		if now() - t0 >= WAIT then go('talk') end
	elseif phase == 'talk' then
		if ms < 1200 then return end
		local tk = talkers[talker]
		if not tk then note('done') pstfDlgTest = nil return end
		who = find(tk[1])
		if who == -1 then note('no ' .. tk[1] .. ' here') talker = talker + 1 return end
		PSTF_CenterOn(who)
		PSTF_EvalAs(who, 'StartDialogNoSet(Protagonist)', 1)
		closed, lines = nil, 0
		note(tk[1] .. ' talks')
		go('dlg')
	elseif phase == 'dlg' then
		local tk = talkers[talker]
		if PSTF_DlgNode() == 0 then
			-- a reply may hand over to another dialogue file: closed only after 1.5 s without a node
			closed = closed or now()
			if lines == 0 and ms < 8000 then return end
			if now() - closed < 1500 then return end
			if lines == 0 then note(tk[1] .. ': the dialogue did not open') end
			note(tk[1] .. ' done after ' .. lines .. ' lines')
			talker = talker + 1
			go('talk')
			return
		end
		if closed then closed = nil t = now() ms = 0 end
		-- the voiced line plays out (channel 7), then a beat to read the replies
		if ms < 900 or (PSTF_VoiceCount(7) > 0 and ms < 20000) then return end
		if ms < 1600 then return end
		lines = lines + 1
		local want = tk[3] or 4
		local r = pick(tk[2] and tk[2][lines] and {tk[2][lines]} or tk[2], lines >= want)
		note(string.format('%s line %d (%d ms): "%s"', tk[1], lines, ms, r and tostring(r.text):sub(1, 70) or 'continue'))
		if r then pstfDlgReplyClick(r.marker) else worldScreen:StepDialog() end
		if lines > want + 3 then worldScreen:StepDialog() end
		go('dlg')
	end
end
