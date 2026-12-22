-- SPDX-License-Identifier: GPL-2.0-or-later
-- The spell area preview against the engine (all-spells save 000000990, real time): every spell with an area is cast for real.
-- Before each cast the preview is aimed the same way (PSTF_SpellAreaAim); when the engine then looks for the creatures in the
-- spell's area (PSTF_AreaSearches, env PSTF_AREA_LOG=1), its centre and radius must be the previewed ones, and the
-- preview at that same tick must take the same creatures. One "spell_areas: RES ..." line each.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\spell_areas.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1';
--     PSTF_AREA_LOG='1'} -Until 'spell_areas: ok|TEST FAIL' -Close -Timeout 600
-- A prefix line picks spells: pstfAreaOnly = 'SPWI502,SPPR303'. `spellarea.preview=0` fails it at once (the toggle check).
local foe, foes = 0x180018, {0x180018, 0x1C001C, 0x290029, 0x1B001B, 0x1D001D, 0x1F001F, 0x220022, 0x230023}
-- resref, script number, whom it is cast at
local list = {
	{'SPPR101', 1101, 'self'}, {'SPPR103', 1103, 'foe'}, {'SPPR105', 1105, 'foe'}, {'SPPR301', 1301, 'foe'}, {'SPPR303', 1303, 'self'},
	{'SPWI108', 2108, 'foe'}, {'SPWI117', 2117, 'foe'}, {'SPWI118', 2118, 'self'}, {'SPWI207', 2207, 'foe'}, {'SPWI212', 2212, 'foe'},
	{'SPWI213', 2213, 'foe'}, {'SPWI215', 2215, 'self'}, {'SPWI217', 2217, 'foe'}, {'SPWI305', 2305, 'foe'}, {'SPWI307', 2307, 'foe'},
	{'SPWI308', 2308, 'foe'}, {'SPWI313', 2313, 'foe'}, {'SPWI401', 2401, 'foe'}, {'SPWI402', 2402, 'foe'}, {'SPWI405', 2405, 'foe'},
	{'SPWI410', 2410, 'foe'}, {'SPWI501', 2501, 'foe'}, {'SPWI502', 2502, 'foe'}, {'SPWI505', 2505, 'foe'}, {'SPWI506', 2506, 'foe'},
	{'SPWI602', 2602, 'self'}, {'SPWI603', 2603, 'foe'}, {'SPWI604', 2604, 'foe'}, {'SPWI701', 2701, 'foe'}, {'SPWI702', 2702, 'foe'},
	{'SPWI705', 2705, 'foe'}, {'SPWI802', 2802, 'foe'}, {'SPWI804', 2804, 'foe'}, {'SPWI805', 2805, 'foe'}, {'SPWI901', 2901, 'foe'},
	{'SPWI902', 2902, 'foe'}, {'SPWI905', 2905, 'foe'}, {'SPWI914', 2914, 'self'},
	-- one target: nothing is shown, and the engine looks for nobody
	{'SPWI101', 2101, 'foe', 'none'}, {'SPWI310', 2310, 'foe', 'none'}, {'SPWI406', 2406, 'self', 'none'}, {'SPWI408', 2408, 'self', 'none'},
	{'SPWI601', 2601, 'self'}, {'SPWI704', 2704, 'self', 'none'}, {'SPWI803', 2803, 'foe', 'none'}, {'SPWI807', 2807, 'foe', 'none'},
	{'SPWI909', 2909, 'foe', 'none'}, {'SPWI912', 2912, 'foe', 'none'},
}
-- the other spells, with `pstfAreaRest = true` as a prefix line (Speak with Dead and Raise Dead need a body: left out)
local rest = {
	{'SPPR102', 1102, 'self', 'none'}, {'SPPR104', 1104, 'self', 'none'}, {'SPPR106', 1106, 'self', 'none'}, {'SPPR201', 1201, 'self', 'none'}, {'SPPR202', 1202, 'self', 'none'},
	{'SPPR204', 1204, 'foe', 'none'}, {'SPPR302', 1302, 'self', 'none'}, {'SPPR307', 1307, 'self', 'none'}, {'SPPR401', 1401, 'self', 'none'}, {'SPPR501', 1501, 'self', 'none'},
	{'SPPR601', 1601, 'self', 'none'}, {'SPWI102', 2102, 'self', 'none'}, {'SPWI103', 2103, 'self', 'none'}, {'SPWI104', 2104, 'self', 'none'}, {'SPWI105', 2105, 'self', 'none'},
	{'SPWI107', 2107, 'foe', 'none'}, {'SPWI111', 2111, 'self', 'none'}, {'SPWI113', 2113, 'foe', 'none'}, {'SPWI114', 2114, 'self', 'none'}, {'SPWI115', 2115, 'foe', 'none'},
	{'SPWI116', 2116, 'foe', 'none'}, {'SPWI119', 2119, 'self', 'none'}, {'SPWI120', 2120, 'foe', 'none'}, {'SPWI121', 2121, 'foe', 'none'}, {'SPWI201', 2201, 'foe', 'none'},
	{'SPWI202', 2202, 'foe', 'none'}, {'SPWI203', 2203, 'self', 'none'}, {'SPWI204', 2204, 'self', 'none'}, {'SPWI205', 2205, 'self', 'none'}, {'SPWI209', 2209, 'self', 'none'},
	{'SPWI211', 2211, 'self', 'none'}, {'SPWI214', 2214, 'self', 'none'}, {'SPWI216', 2216, 'self', 'none'}, {'SPWI218', 2218, 'foe', 'none'}, {'SPWI219', 2219, 'self', 'none'},
	{'SPWI301', 2301, 'foe', 'none'}, {'SPWI304', 2304, 'self', 'none'}, {'SPWI309', 2309, 'foe', 'none'}, {'SPWI311', 2311, 'self', 'none'}, {'SPWI312', 2312, 'self', 'none'},
	{'SPWI314', 2314, 'self', 'none'}, {'SPWI409', 2409, 'self', 'none'}, {'SPWI504', 2504, 'self', 'none'},
}
if pstfAreaRest then list = rest end
local f, n, mages, grace, cast, bad, good, turn = 0, 0, {}, nil, nil, {}, 0, 0
local old, seen = {}, {}  -- searches of earlier spells that still go on
local slow = {SPWI603 = 600, SPWI802 = 700, SPWI705 = 600, SPWI902 = 800, SPWI905 = 500, SPWI914 = 600}  -- ticks until the first search
local notself = {SPWI506 = true}  -- the engine skips the caster after the search
local function note(m) PSTF_Note('spell_areas: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: spell_areas: ' .. m) PSTF_SpellAreaAim() pstfTestTick = nil end
local function slotOf(name)
	local i = 0
	for v in PSTF_PartyNames():gmatch('[^,]+') do
		if v == name then return i end
		i = i + 1
	end
	return -1
end
local function set(s)
	local t = {}
	for id in (s or ''):gmatch('%x+') do t[id] = true end
	return t
end
-- circles {x, y, r} or a polygon {x, y, ..}
local function shape(s)
	local c, p = {}, s:match('poly([%d%s,%-]+)')
	for x, y, r in s:gmatch('circle (%-?%d+),(%-?%d+) r (%d+)') do c[#c + 1] = {tonumber(x), tonumber(y), tonumber(r)} end
	local pts = {}
	if p then for v in p:gmatch('%-?%d+') do pts[#pts + 1] = tonumber(v) end end
	return c, pts
end
local function near(a, b, by) return math.abs(a - b) <= by end
local function aim(c) return PSTF_SpellAreaAim(c.who, c.s[1], c.x, c.y, c.target) end

-- the nearest enemy, as the script's own target: a wide foes-only spell lists the enemies
local function nearest(who)
	local px, py = PSTF_SpritePos(who, 1)
	local _, _, takes = PSTF_SpellAreaAim(who, 'SPPR103', px, py, -1)
	local best, at
	for id in takes:gmatch('%x+') do
		local x, y = PSTF_SpritePos(tonumber(id, 16), 1)
		local d = (x - px) ^ 2 + ((y - py) * 4 / 3) ^ 2
		if not at or d < at then best, at = tonumber(id, 16), d end
	end
	PSTF_SpellAreaAim()
	return best
end

-- is this search of the engine's the one shown? nil = no such picture (another spell's, still going on), '' = yes, else what differs
local function judge(c, line)
	local ec, ep = shape(line)
	if #ep > 0 then
		local _, mp = shape(c.shown)
		if #mp ~= 6 or #ep ~= 6 then return nil end
		for i = 1, 6 do if not near(ep[i], mp[i], 30) then return nil end end
		return ''
	end
	local e = ec[1]
	if not e then return nil end
	local hit
	for _, shown in ipairs(c.pictures) do  -- as shown on any tick since the cast: the target walks
		for _, m in ipairs((shape(shown))) do if near(m[1], e[1], 25) and near(m[2], e[2], 25) and m[3] == e[3] then hit = m end end
	end
	if not hit then return nil end
	if #(shape(c.shown)) > 1 or c.s[1] == 'SPWI215' then return '' end  -- eight circles: each search is one; Knock takes locks
	-- the same tick, round the engine's own centre: whom does the preview take?
	local _, _, takes = PSTF_SpellAreaAim(c.who, c.s[1], e[1], e[2] + ((c.s[1] == 'SPWI305' or c.s[1] == 'SPWI313') and 30 or 0), -1)
	local extra, missing = '', ''
	local t, f2 = set(takes:gsub('%+', '')), set(line:match('found(.*)') or '')
	if notself[c.s[1]] then f2[string.format('%X', c.who)] = nil end
	if c.s[1] == 'SPWI902' then t[string.format('%X', c.target)] = nil end  -- its target burns without being looked for
	for id in pairs(t) do if not f2[id] then extra = extra .. ' ' .. id end end
	for id in pairs(f2) do if not t[id] then missing = missing .. ' ' .. id end end
	if extra .. missing == '' then return '' end
	return 'others taken: shown only' .. extra .. '; engine only' .. missing
end

function pstfTestTick()
	f = f + 1
	if f == 3 then
		grace = PSTF_PartyId(slotOf('Grace'))
		for _, who in ipairs({'Nameless', 'Ignus', "Dak'kon"}) do
			local sl = slotOf(who)
			if sl >= 0 then
				mages[#mages + 1] = PSTF_PartyId(sl)
				for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', sl) end
			end
		end
		if #mages == 0 or not grace then return fail('no casters: use the all-spells save') end
		C:Eval('ChangeStat(Myself,LEVEL,14,SET)', slotOf('Grace'))
		if pstfAreaOnly then
			local l = {}
			for _, s in ipairs(list) do if pstfAreaOnly:find(s[1], 1, true) then l[#l + 1] = s end end
			list = l
		end
		PSTF_MakeEnemy(foe)
		PSTF_EvalAs(foe, 'ChangeAIScript("",OVERRIDE)')
		return
	end
	if f < 20 then return end
	if f % 10 == 0 then
		PSTF_SetHp(foe, 1000, 1000)
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p ~= -1 then PSTF_SetHp(p, 300, 300) end
		end
	end
	if not cast then
		if f < (n > 0 and turn or 0) then return end
		n = n + 1
		local s = list[n]
		if not s then
			PSTF_SpellAreaAim()
			if #bad > 0 then return fail(#bad .. ' of ' .. #list .. ' differ: ' .. table.concat(bad, ', ')) end
			PSTF_Note('spell_areas: ok, ' .. good .. ' spells')
			pstfTestTick = nil
			return
		end
		local who = s[2] < 2000 and grace or mages[n % #mages + 1]
		-- some spells kill for good (Cone of Cold): the next thug takes over
		local _, _, hp = PSTF_SpritePos(foe, 1)
		while (not hp or hp <= 0) and #foes > 1 do
			table.remove(foes, 1)
			foe = foes[1]
			_, _, hp = PSTF_SpritePos(foe, 1)
			if hp and hp > 0 then
				note(string.format('%X takes over as the target', foe))
				PSTF_MakeEnemy(foe)
				PSTF_EvalAs(foe, 'ChangeAIScript("",OVERRIDE)')
			end
		end
		local px, py = PSTF_SpritePos(who, 1)
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', px + 110, py + 15), 1)
		cast = {s = s, who = who, target = s[3] == 'foe' and foe or who, at = f, x = 0, y = 0}
		return
	end
	local c = cast
	if not c.ready then
		-- the foe's jump waits for whatever it was doing
		local px, py = PSTF_SpritePos(c.who, 1)
		local fx, fy = PSTF_SpritePos(foe, 1)
		local d = math.sqrt((fx - px) ^ 2 + (fy - py) ^ 2)
		if f - c.at < 6 or (d < 70 or d > 160) and f - c.at < 90 then
			if f - c.at > 6 and f % 15 == 0 then PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', px + 110, py + 15), 1) end
			return
		end
		c.ready, c.at = true, f - 6
	end
	if f - c.at == 6 then
		if c.s[3] == 'foe' then c.target = nearest(c.who) or foe end
		c.x, c.y = PSTF_SpritePos(c.target, 1)
		local on, shown, takes = aim(c)
		c.shown, c.pictures, c.others = shown, c.before or {}, {}
		c.pictures[#c.pictures + 1] = shown
		if (on == 1) == (c.s[4] == 'none') then return fail(c.s[1] .. ': the preview shows ' .. (on == 1 and shown or 'nothing')) end
		PSTF_AreaSearches()
		c.takes, c.casts = takes, PSTF_Casts(c.who)
		PSTF_EvalAs(c.who, string.format('SpellNoDec(%s,%d)', c.s[3] == 'foe' and 'NearestEnemyOf(Myself)' or 'Myself', c.s[2]), 1)
		return
	end
	if f - c.at < 7 then return end
	c.x, c.y = PSTF_SpritePos(c.target, 1)
	local _, shown = aim(c)
	if c.s[4] ~= 'none' and shown ~= '' then c.pictures[#c.pictures + 1] = shown end
	for line in PSTF_AreaSearches():gmatch('[^;]+') do
		local key = line:match('(.-) filter') or line
		if not c.done and not old[key] and not line:find(' r 1000 ', 1, true) then  -- r 1000: a cutscene spell hides the bystanders
			local why
			if c.s[4] ~= 'none' then why = judge(c, line) end
			if why then
				note(string.format('%s %s: %s | shown %s | engine %s', c.s[1], why ~= '' and 'DIFFERS' or 'ok', why, c.shown, line))
				if why ~= '' then bad[#bad + 1] = c.s[1] else good = good + 1 end
				c.done = f
			else
				local px, py = PSTF_SpritePos(c.who, 1)
				c.others[key] = line .. string.format(' (caster at %d,%d)', px, py)
			end
		end
		seen[key] = true
	end
	if c.s[4] == 'none' and not c.went and PSTF_Casts(c.who) ~= c.casts then c.went = f end
	if c.s[4] == 'none' and not c.done and (c.went and f - c.went > 90 or f - c.at > 290) then
		c.done = f - 9
		local n0 = 0
		for _, l in pairs(c.others) do n0 = n0 + 1 note(c.s[1] .. ' DIFFERS: one target, but the engine looks ' .. l) end
		if n0 == 0 and not c.went then
			bad[#bad + 1] = c.s[1]
			note(c.s[1] .. ' DIFFERS: it was not cast')
		elseif n0 == 0 then good = good + 1 note(c.s[1] .. ' ok: no area, no search') else bad[#bad + 1] = c.s[1] end
	end
	-- a miss (Ice Knife lands behind) or a cast the caster was not ready for: again, twice at most
	if not c.done and c.s[4] ~= 'none' and f - c.at > (slow[c.s[1]] or 300) - 10 and (c.again or 0) < 2 then
		cast = {s = c.s, who = mages[(n + (c.again or 0) + 1) % #mages + 1], target = c.target, at = f, x = 0, y = 0, again = (c.again or 0) + 1, before = c.pictures}
		if c.s[2] < 2000 then cast.who = grace end
		old = seen
		return
	end
	if c.done and f - c.done > 3 or f - c.at > (slow[c.s[1]] or 300) then
		if not c.done then
			note(c.s[1] .. ' DIFFERS: the engine never looked there; shown ' .. c.shown)
			for _, l in pairs(c.others) do note(c.s[1] .. '   it looked ' .. l) end
			bad[#bad + 1] = c.s[1]
		end
		PSTF_SpellAreaAim()
		PSTF_Unapply(c.target, c.s[1])
		PSTF_Unapply(c.who, c.s[1])
		old = seen
		cast, turn = nil, f + 4
	end
end
