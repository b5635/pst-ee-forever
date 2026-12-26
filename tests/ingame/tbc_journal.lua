-- SPDX-License-Identifier: GPL-2.0-or-later
-- Journal/bestiary popups out of a turn-based fight ([tbc] hide_journal), Hive save 000000126:
--   1. before any fight Book of Torment's journal (JOURNAL_NEW) and its bestiary popup (JOURNAL_NEW_BESTIARY) are
--      pushed and stay up while there is no fight;
--   2. a hostile thug beside the Nameless One starts a turn-based fight: the watch (pstfHudGuard ->
--      pstfJournalWatch) pops both and remembers them (bestiary first, the top one), and the fight runs;
--   3. a journal page opened mid-fight (JOURNAL_NEW_MODE) is popped again and remembered like the rest;
--   4. the fight ends (the thug at 1 HP, the party AI finishes it): all three are pushed back, bottom first;
--   5. the toggle check: with hide_journal off (PSTF_OptSet) a second fight leaves JOURNAL_NEW up through it.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_journal.lua
--     -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_journal: ok|TEST FAIL' -Close -Timeout 400
local BOOK, OVER, FIRST, vanilla = 'JOURNAL_NEW', 'JOURNAL_NEW_BESTIARY', 'JOURNAL_NEW_BESTIARY', false
local f, step, at, foe = 0, 0, 0, nil
local function fail(m)
	PSTF_Note('TEST FAIL: tbc_journal: ' .. m)
	PSTF_OptSet('tbc.hide_journal', 1)
	pstfTestTick = nil
end
local function on(name) return Infinity_IsMenuOnStack(name) end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		if not on(BOOK) then Infinity_PushMenu(BOOK) end
		if not on(BOOK) then  -- no Book of Torment: the game's own journal, which is one menu
			BOOK, OVER, FIRST, vanilla = 'JOURNAL', 'JOURNAL', 'JOURNAL', true
			PSTF_Note('tbc_journal: Book of Torment is not installed, the journal is JOURNAL')
			if not on(BOOK) then Infinity_PushMenu(BOOK) end
			return
		end
		if not on(OVER) then Infinity_PushMenu(OVER) end
		return
	end
	if f == 6 and not (on(BOOK) and on(OVER)) then
		return fail('the journal and its bestiary popup did not stay up before any fight')
	end
	if f == 8 then
		foe = PSTF_MakeEnemyNearest()
		if not foe or foe == -1 then return fail('no hostile nearest to make an enemy') end
		PSTF_Note('tbc_journal: journal and bestiary up, nearest made hostile')
		return
	end
	local cur = PSTF_TbcCurrent()
	if step == 0 then
		if cur ~= -1 then
			step, at = 1, f
			PSTF_SetHp(foe, 1, 1)  -- the fight is about the menus, not the fight: one hit ends it
			return
		end
		if f > 300 then return fail('no fight started with a hostile beside the party') end
		return
	end
	if step == 1 then
		if on(BOOK) or on(OVER) then
			if f - at > 30 then return fail('the journal is still up 30 ticks into the fight') end
			return
		end
		if pstfJournalHidden and pstfJournalHidden[1] == FIRST and (vanilla or pstfJournalHidden[2] == BOOK) then
			PSTF_Note('tbc_journal: fight on, journal and bestiary hidden and remembered: ' .. table.concat(pstfJournalHidden, ','))
			Infinity_PushMenu(vanilla and BOOK or 'JOURNAL_NEW_MODE')
			step, at = 2, f
		elseif f - at > 60 then
			return fail('the fight ran but the open journal was never remembered (pstfJournalHidden empty?)')
		end
		return
	end
	if step == 2 then
		if on(vanilla and BOOK or 'JOURNAL_NEW_MODE') then return fail('a journal page opened mid-fight stays up') end
		local known = false
		for _, n in ipairs(pstfJournalHidden or {}) do
			if n == (vanilla and BOOK or 'JOURNAL_NEW_MODE') then known = true end
		end
		if not known then return fail('a journal page opened mid-fight was not remembered') end
		PSTF_Note('tbc_journal: JOURNAL_NEW_MODE opened mid-fight: hidden and remembered like the rest')
		step, at = 3, f
		return
	end
	if step == 3 then
		if cur == -1 then
			step, at = 4, f
			return
		end
		if f - at > 600 then return fail('the fight did not end (the thug was at 1 HP)') end
		return
	end
	if step == 4 then
		if not (on(BOOK) and on(OVER)) then
			return fail('after the fight the journal/bestiary did not come back (journal ' .. tostring(on(BOOK))
				.. ', bestiary ' .. tostring(on(OVER)) .. ')')
		end
		if not vanilla and not on('JOURNAL_NEW_MODE') then return fail('the mid-fight journal page did not come back') end
		PSTF_Note('tbc_journal: fight over: journal, bestiary and the mid-fight page all back')
		PSTF_OptSet('tbc.hide_journal', 0)
		step, at = 5, f
		return
	end
	if step == 5 then
		-- the toggle check: with the option off the journal stays up through a fight
		if PSTF_TbcCurrent() == -1 and f - at > 20 then  -- cards keep the last fight's list: the probe says it
			foe = PSTF_MakeEnemyNearest()
			if not foe or foe == -1 then return fail('no second hostile to make') end
			PSTF_SetHp(foe, 1, 1)
			step, at = 6, f
			return
		end
		if f - at > 120 then return fail('no fight-free moment for the toggle check') end
		return
	end
	if step == 6 then
		if PSTF_TbcCurrent() ~= -1 and on(BOOK) then
			PSTF_Note('tbc_journal: hide_journal off: the journal stays up through the fight')
			step, at = 7, f
			return
		end
		if PSTF_TbcCurrent() == -1 and f - at > 30 then return fail('the second fight never started') end
		if f - at > 120 then return fail('with hide_journal off the journal did not stay up in the fight') end
		return
	end
	if step == 7 then
		if f - at == 20 then
			Infinity_PopMenu(BOOK)  -- the world visible again: the fight can finish
			PSTF_OptSet('tbc.hide_journal', 1)
			step, at = 8, f
			return
		end
		return
	end
	if step == 8 then
		if PSTF_TbcCurrent() == -1 then
			PSTF_Note('tbc_journal: ok')
			pstfTestTick = nil
		elseif f - at > 600 then
			return fail('the last fight did not end')
		end
		return
	end
end
