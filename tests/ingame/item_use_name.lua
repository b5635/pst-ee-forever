-- SPDX-License-Identifier: GPL-2.0-or-later
-- An item in use shows its name over its user ([tbc] item_names) and the Needle and Thread is heard ([sound] needle_sound: opcode 174 in our
-- NEEDLE.ITM), out of a fight, all by the Nameless One: 1. on himself; 2. on an ally; 3. Bandages: a name, no needle; 4. item_names off: he is
-- healed and heard, no name (the toggle check); 5. on the inventory screen: the name and the sound when the world is back.
-- With needle_sound=0 (tools\with_ini.ps1 -Set 'sound.needle_sound=0' -Run { .. }) the same must run without a sound.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\item_use_name.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--     -Until 'item_use_name: ok|TEST FAIL' -Timeout 100
local me, ally, f, step, at = -1, -1, 0, 0, 0
local named0, played0, hp0, opened, drunk = 0, 0, 0, false, false
local parts = {
	{item = 'NEEDLE', on = 'Myself', names = 1, sounds = 1, refs = {246, 3386}},
	{item = 'NEEDLE', on = 'Player2', names = 1, sounds = 1, refs = {246, 3386}},
	{item = 'BANDAGE', on = 'Myself', names = 1, sounds = 0},
	{item = 'NEEDLE', on = 'Myself', names = 0, sounds = 1, off = true},
	{item = 'NEEDLE', names = 1, sounds = 1, inventory = true, refs = {246, 3386}},
}
local function done(m) PSTF_Note(m) PSTF_ItemNames(1) pstfDlgTest = nil end
local function fail(m) done('TEST FAIL: item_use_name: part ' .. step .. ': ' .. m) end
local function named() local _, n = PSTF_ItemNames() return n end
local heard, playing, needle = 0, false, PSTF_NeedleSound() == 1
local function sounds() return heard end  -- times PFNEEDLE started
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h end
local function shown(refs)
	for i = 1, 24 do
		local on, _, _, _, _, _, _, t, _, _, _, _, _, _, _, id = PSTF_CombatText(i)
		if on == 1 and id == me then
			for _, r in ipairs(refs) do if t == Infinity_FetchString(r) then return t end end
		end
	end
end
local function drink()
	local who = id
	if not who then for k in pairs(characters or {}) do who = k break end end
	local c = characters and characters[who]
	for _, q in pairs(c and c.equipment or {}) do
		if q.item and q.item.icon == 'II004' and q.useMode and q.useMode ~= -1 then Infinity_OnUseButtonClick(q.id, q.useMode) return true end
	end
end
function pstfDlgTest()
	f = f + 1
	local now = PSTF_SoundCopies('PFNEEDLE') > 0
	if now and not playing then heard = heard + 1 PSTF_Note('item_use_name: part ' .. step .. ': PFNEEDLE plays') end
	playing = now
	if f == 20 then
		me, ally = PSTF_PartyId(0), PSTF_PartyId(1)
		PSTF_EvalAs(me, 'GiveItemCreate("NEEDLE",Myself,9,0,0)', 0)
		PSTF_EvalAs(me, 'GiveItemCreate("BANDAGE",Myself,5,0,0)', 0)
		local x, y = PSTF_SpritePos(me, 1)
		PSTF_EvalAs(ally, string.format('JumpToPoint([%d.%d])', math.floor(x + 25), math.floor(y)), 1)
	end
	if f < 120 then return end
	local p = parts[step]
	if not p or (at > 0 and f - at > 100 and p.over) then
		step, at = step + 1, f
		p = parts[step]
		if not p then return done('item_use_name: ok') end
		PSTF_ItemNames(p.off and 0 or 1)
		local target = p.on == 'Player2' and ally or me
		p.target = target
		PSTF_SetHp(target, 20, 200)
		named0, played0, hp0 = named(), sounds(), 20
		if p.inventory then e:GetActiveEngine():SelectEngine(e:GetEngineInventory())
		else PSTF_EvalAs(me, string.format('UseItem("%s",%s)', p.item, p.on), 1) end
		return
	end
	if p.over then return end
	if p.inventory and not drunk then
		if f - at < 60 then return end
		if not drink() then return fail('no Needle and Thread to click in the inventory') end
		drunk, at = true, f
		return
	end
	if p.inventory and not opened then
		if f - at < 30 then return end
		local _, _, waiting = PSTF_ItemNames()
		if named() ~= named0 or waiting ~= 1 then return fail('the name did not wait for the world') end
		e:GetActiveEngine():SelectEngine(worldScreen)
		opened, at = true, f
		return
	end
	if hp(p.target) <= hp0 then
		if f - at > 900 then return fail('the item healed nobody') end
		return
	end
	if named() - named0 < p.names and f - at < 900 then return end
	p.text = p.text or (p.refs and p.names > 0 and shown(p.refs))
	if p.settle == nil then p.settle = f end
	if (f - p.settle < 90 or playing or needle and heard - played0 < p.sounds) and f - p.settle < 700 then return end
	local s, want = sounds(), needle and p.sounds or 0
	if named() - named0 ~= p.names then return fail('names shown: ' .. (named() - named0) .. ', not ' .. p.names) end
	if s - played0 ~= want then return fail('sounds played: ' .. (s - played0) .. ', not ' .. want) end
	if p.refs and p.names > 0 and not p.text then return fail('its name is not over the Nameless One') end
	PSTF_Note(string.format('item_use_name: part %d: hp %d -> %d, name "%s", sounds %d', step, hp0, hp(p.target), tostring(p.text), s - played0))
	p.over = true
end
