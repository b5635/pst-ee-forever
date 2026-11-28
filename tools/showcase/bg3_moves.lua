-- SPDX-License-Identifier: GPL-2.0-or-later
-- BG3 Short clip "moves" (the Hive, save 000000126), played with the real mouse: the Nameless One clicks Run on the
-- hotbar and dashes in (dust trail); warriors click Trip, then the thug, until one is knocked down; then a party
-- member in a thug's reach looks at a spot away from it (the preview warns "Provokes attack of opportunity") and
-- walks off: the thug swings. Last, one clicks Withdraw and backs off safely. Env PSTF_TEST_TICK=1.
H.id = 'bg3_moves'
local function stats()
	local t = {}
	for n in string.gmatch(PSTF_MoveStats(), '(%-?%d+)') do t[#t + 1] = tonumber(n) end
	return {prone = t[8] or 0, aooSwung = t[10] or 0}
end
local function warrior(id)
	local c = PSTF_Class(id)
	return c == 2 or c == 6 or c == 7 or c == 8 or c == 9 or c == 10 or c == 12 or c == 16 or c == 17
end
-- a spot `px` from `id`, on its far side from `from`
local function away(id, from, px)
	local ax, ay = H.pos(id)
	local bx, by = H.pos(from)
	local dx, dy = ax - bx, ay - by
	local len = math.max(1, math.sqrt(dx * dx + dy * dy))
	return ax + dx / len * px, ay + dy / len * px * 0.75
end
local s0
local ran, downed, aoo, withdrew, tries = false, false, false, false, 0
local function checkDown()
	if not downed and stats().prone > s0.prone then downed = true H.note('a thug is knocked down') end
end
H.run(function()
	H.waitMs(13000)
	H.calibrate()
	H.step(function()
		local first = PSTF_MakeEnemyNearest()
		H.foes = {first}
		PSTF_SetHp(first, 120, 120)
		H.makeFoes({0x180018}, 120)
		for _, k in ipairs(H.foes) do
			PSTF_EvalAs(k, 'ChangeStat(Myself,SAVEVSDEATH,20,SET)', 0)
			PSTF_EvalAs(k, 'ChangeStat(Myself,ARMORCLASS,10,SET)', 0)
		end
		H.foeFloor = 30
		s0 = stats()
		local tno = PSTF_PartyId(0)
		table.insert(H.ticks, checkDown)
		H.fight{
			turn = function(id)
				local foe = H.nearestFoe(id)
				if not foe then PSTF_EndTurn() return end
				if id == tno and not ran then
					ran = true
					H.note('Nameless runs')
					H.barClick(function() return H.barMove('run') end, 700)
					H.step(function()
						local fx, fy = H.pos(foe)
						local ax, ay = H.pos(id)
						local d = math.max(1, math.sqrt((fx - ax) ^ 2 + (fy - ay) ^ 2))
						H.hoverWorld(fx - (fx - ax) / d * 45 + H.rnd(-20, 20), fy - (fy - ay) / d * 34 + 24)
						H.waitMs(900)
						H.clickHere()
						H.finishWalk(id)
					end)
					return
				end
				if downed and not aoo and H.dist(id, foe) < 75 then
					aoo = true
					local x, y = away(id, foe, 210)
					H.note(string.format('%s walks out of %X\'s reach', H.nameOf(id), foe))
					H.hoverWorld(x - 70, y + 20)
					H.waitMs(700)
					H.hoverWorld(x, y)
					H.waitMs(1700)  -- the warning above the distance
					H.clickHere()
					H.finishWalk(id)
					return
				end
				if aoo and not withdrew and H.dist(id, foe) < 75 then
					withdrew = true
					local x, y = away(id, foe, 130)
					H.note(string.format('%s withdraws', H.nameOf(id)))
					H.barClick(function() return H.barMove('withdraw') end, 700)
					H.hoverWorld(x, y)
					H.waitMs(1300)
					H.clickHere()
					H.finishWalk(id)
					return
				end
				if not downed and warrior(id) and tries < 30 then
					tries = tries + 1
					H.note(string.format('%s trips (try %d)', H.nameOf(id), tries))
					H.barClick(function() return H.barMove('trip') end, 600)
				end
				H.attackTurn(id, foe)
			end,
			enemy = function(id) if math.random() < 0.4 then H.lookAt(id) end end,
			stop = function() return withdrew and H.cur() ~= -1 and not H.isParty(H.cur()) end,
			ms = 420000,
		}
		H.step(function()
			H.note(string.format('ran %s, downed %s, aoo %s (swung %d), withdrew %s', tostring(ran), tostring(downed),
				tostring(aoo), stats().aooSwung - s0.aooSwung, tostring(withdrew)))
		end)
		H.waitMs(5000)
	end)
end)
