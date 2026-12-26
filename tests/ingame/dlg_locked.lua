-- SPDX-License-Identifier: GPL-2.0-or-later
-- Dialogue rolls off, locked replies shown ([dialogue] rolls=0, show_locked=1): the reply the engine hides for a low STR is
-- listed grey with its own words, can't be clicked and brings up no roll panel; one_per_stat=1 (set live) leaves
-- only the ordinary reply with the same words, and so does show_locked=0, as in the original game.
-- Run: tools\with_ini.ps1 -Set 'dialogue.rolls=0','dialogue.show_locked=1','dialogue.show_text=1','dialogue.one_per_stat=0' -Run { tools\launch.ps1 -Save 000000126
--      -Lua tests\ingame\dlg_locked.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'dlg_locked: ok|TEST FAIL' -Close -Timeout 90 }
-- Toggle check: with show_locked=0 in the ini it fails with "did not open": no dialogue hook goes in, so PSTF_DlgNode stays 0. Same skeleton as dlgroll.lua (DSKELW, STR over 12).
-- Shots with env PSTF_CMD_DIR (any folder): pst_forever/logs/dlg_locked_{shown,once,hidden}.bmp
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: dlg_locked: ' .. msg) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local phase, t, tno, speaker, pass, steps, lastNode = 'start', now(), -1, -1, 1, 0, 0
local function go(p) phase, t = p, now() end

local function talk()
	PSTF_EvalAs(tno, 'DestroyPartyItem("PRYBAR",1)')
	PSTF_EvalAs(tno, 'SetGlobal("Skeleton_Examine","GLOBAL",1)')
	PSTF_EvalAs(tno, 'SetGlobal("Morte_Skel_Mort_Quip2","GLOBAL",1)')
	PSTF_EvalAs(speaker, 'StartDialogOverride("DSKELW",Protagonist)', 1)
end
local function rows()
	if #dialogOverflowTable > 0 then displayOverflowResponses() end
	local roll, plain
	for k, v in ipairs(dialogTable) do
		if v.pstfRoll then roll = k elseif v.marker ~= nil then plain = v.marker end
	end
	return roll, plain
end

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 1500 then return end
		tno = PSTF_PartyId(0)
		for s = 1, 7 do if PSTF_PartyId(s) ~= -1 then speaker = PSTF_PartyId(s) end end
		if tno == -1 or speaker == -1 then return fail('need the Nameless One and one more party member') end
		talk()
		go('open')
	elseif phase == 'open' then
		if PSTF_DlgNode() == 0 or PSTF_DlgNode() == lastNode then
			if ms > 6000 then return fail('the dialogue did not open') end
			return
		end
		if ms < 1000 then return end
		lastNode = PSTF_DlgNode()
		local k, plain = rows()
		local state = PSTF_DlgState()
		if not plain then return fail('no normal replies') end
		if not state:find('8/203/-1/3931[', 1, true) then  -- reply 8, STR over 12, hidden by the engine
			 return fail('another node: ' .. state) end
		if pass == 1 then
			if not k then return fail('the locked reply is not listed') end
			local m, txt = dialogTable[k].marker, getDialogEntryText(k)
			note('dlg_locked: row ' .. k .. ' (reply ' .. m .. '): ' .. txt)
			if not txt:find('^0xff808080[', 1, true) or not txt:find('pry', 1, true) then return fail('row text ' .. txt) end
			if not state:find(m .. ':STR:13:10:', 1, true) or not state:find(':shown,', 1, true) then return fail('state ' .. state) end
			if getDialogRowClickable(k) then return fail('the row takes clicks') end
			worldPlayerDialogSelection = k
			if getDialogEntryText(k) ~= txt or pstfDlgIconOn() then return fail('the row lights up under the mouse') end
			pstfDlgReplyClick(m)
			worldPlayerDialogSelection = 0
			if pstfDr and pstfDr.open then return fail('a click opened the roll panel') end
			if PSTF_DlgRoll(m) ~= -1 then return fail('the reply could be rolled for') end
		elseif k then
			return fail('the locked reply is listed on pass ' .. pass)
		end
		go('shot')
	elseif phase == 'shot' then
		if ms < 700 then return end
		if PSTF_DlgNode() ~= lastNode then return fail('the dialogue moved on by itself') end
		if PSTF_Shot then PSTF_Shot('pst_forever/logs/dlg_locked_' .. ({ 'shown', 'once', 'hidden' })[pass] .. '.bmp') end
		go('leave')
	elseif phase == 'leave' then
		if PSTF_DlgNode() == 0 then
			if ms < 1000 then return end
			if pass == 3 then
				note('dlg_locked: ok')
				pstfDlgTest = nil
				return
			end
			local st = PSTF_OptSet('dialogue.' .. (pass == 1 and 'one_per_stat' or 'show_locked'), pass == 1 and 1 or 0)
			if st ~= 1 then return fail('the switch is not live (' .. tostring(st) .. ')') end
			pass, steps, lastNode = pass + 1, 0, 0
			talk()
			go('open')
			return
		end
		if ms < 900 then return end
		local _, plain = rows()
		if plain and steps == 0 then pstfDlgReplyClick(plain) else worldScreen:StepDialog() end
		steps, t = steps + 1, now()
		if steps > 20 then return fail('could not leave the dialogue') end
	end
end
