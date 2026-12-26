// SPDX-License-Identifier: GPL-2.0-or-later
// The dialogue rolls' Lua chunk (pure text: compiled by tests/unit/test_lua_syntax.cpp).
#include "modules/dlgroll/dlgroll_menu.h"

namespace pstf::dlgroll {
namespace {

const char* kLua = R"LUA(
pstfDlg = pstfDlg or { rows = {}, node = 0 }
local function area(name, x, y, w, h) Infinity_SetArea(name, math.floor(x), math.floor(y), math.floor(w), math.floor(h)) end

-- every reply click of the dialogue list goes through here (UI.MENU's calls are rewritten to this)
function pstfDlgReplyClick(marker)
	if marker == nil then return end  -- another player's roll row
	local r = pstfDlg.rows[marker]
	if r then
		if r.state == 'locked' then pstfDrOpenRow(marker) end
		return
	end
	worldScreen:OnDialogReplyClick(marker)
end
pstfDlgOrigText = pstfDlgOrigText or getDialogEntryText
function getDialogEntryText(row)
	local t = dialogTable[row]
	if t and t.pstfRoll then return pstfDlgRowText(t.far or t.marker, row == worldPlayerDialogSelection) end
	return pstfDlgOrigText(row)
end
-- Other UI mods draw the reply rows with their own copies of getDialogEntryText that read dialogTable[row].text
-- directly (Book of Torment's SDB skin: getDialogEntryText2, TTON skin: getDialogEntryText3), so a roll row would
-- show as a blank line there. Every global function named getDialogEntryText<something> gets the same roll row
-- check, and Book of Torment's setDlgResponsesColor skips roll rows. Run when this chunk loads and again at every node (a mod that defines one later is caught too); the
-- names go to the log once (PSTF_DlgWrapped).
pstfDlgWrappers = pstfDlgWrappers or setmetatable({}, { __mode = 'k' })  -- our wrapper -> name
pstfDlgWrapped, pstfDlgWrapSent = {}, nil
function pstfDlgWrapRowText()
	local names = {}
	for k, v in pairs(_G) do
		if type(k) == 'string' and type(v) == 'function' and not pstfDlgWrappers[v]
			and ((k ~= 'getDialogEntryText' and k:sub(1, 18) == 'getDialogEntryText') or k == 'setDlgResponsesColor') then
			names[#names + 1] = k
		end
	end
	table.sort(names)
	for _, k in ipairs(names) do
		local orig = _G[k]
		local w
		if k == 'setDlgResponsesColor' then
			-- Book of Torment's "colour clicked responses" saves a key per clicked row's text in Baldur.lua: a roll
			-- row's text is a blank placeholder, so its click saves nothing
			w = function(row, ...)
				local t = dialogTable and dialogTable[row]
				if t and t.pstfRoll then return end
				return orig(row, ...)
			end
		else
			w = function(row, ...)
				local t = dialogTable and dialogTable[row]
				if t and t.pstfRoll then return pstfDlgRowText(t.far or t.marker, row == worldPlayerDialogSelection) end
				return orig(row, ...)
			end
		end
		pstfDlgWrappers[w] = k
		_G[k] = w
		pstfDlgWrapped[#pstfDlgWrapped + 1] = k
	end
	return names
end
function pstfDlgWrapReport()
	local new = pstfDlgWrapRowText()
	if pstfDlgWrapSent and #new == 0 then return end
	pstfDlgWrapSent = true
	if PSTF_DlgWrapped then PSTF_DlgWrapped(table.concat(pstfDlgWrapped, ', ')) end
end
pstfDlgWrapRowText()
pstfDlgOrigClickable = pstfDlgOrigClickable or getDialogRowClickable
function getDialogRowClickable(row)
	local t = dialogTable[row]
	if t and t.pstfRoll then
		local r = pstfDlg.rows[t.marker or -1]
		return r ~= nil and r.state == 'locked'
	end
	return pstfDlgOrigClickable(row)
end
-- colour codes are ^0xAABBGGRR
function pstfDlgRowText(i, hover)
	local r = type(i) == 'table' and i or pstfDlg.rows[i]  -- a table: another player's row (pstfDlgFar)
	if not r then return '' end
	local lead = r.lead or '    '
	if r.state == 'failed' then
		return '    ^0xff3c3c8c[' .. pstfTx('roll.failed_tag', r.ab) .. ']^- ^0xff5c4c60' .. r.obscured .. '^-'
	end
	if r.state == 'shown' then  -- rolls are off: plain grey, also under the mouse
		return '    ^0xff808080[' .. r.ab .. ']^- ^0xff6a6a6a' .. r.obscured .. '^-'
	end
	if hover then
		return lead .. '^0xff7ad2ff[' .. r.ab .. ']^- ^0xffe0c8d8' .. r.obscured .. '^-'
	end
	return lead .. '^0xff4f9fcf[' .. r.ab .. ']^- ^0xff8a6a8a' .. r.obscured .. '^-'
end
local function pstfDlgInsert(row)
	local function place(tab)
		for k, v in ipairs(tab) do
			if v.marker ~= nil and v.marker > row.marker then table.insert(tab, k, row) return true end
		end
		return false
	end
	if place(dialogTable) then return end
	if #dialogOverflowTable > 0 then
		if not place(dialogOverflowTable) then table.insert(dialogOverflowTable, row) end
		return
	end
	table.insert(dialogTable, row)
end
-- The game often has one reply twice, for a low and a high ability, with the same words. With dialogue.one_per_stat
-- (pstfDlg.one) the player sees one line for it. open.words = the normal replies listed: words -> reply (false = a roll row
-- stands in for it already), open.seen = ability and words that have a row. Returns 'drop' (no row), the normal reply this roll
-- row stands in for, or nil (a row of its own). The stand-in keeps the reply's number and words; after a failed roll the
-- normal reply is back in its place.
function pstfDlgTwin(r, open)
	r.lead, r.plain = nil, nil
	if not pstfDlg.one then return nil end
	local words = Infinity_FetchString(r.strref)
	local key = r.ab .. ':' .. words
	if open.seen[key] then return 'drop' end
	open.seen[key] = true
	local o = open.words[words]
	if o == nil then return nil end
	if r.state ~= 'locked' then return 'drop' end
	open.words[words] = false
	if o then r.obscured = words end  -- no secret: the normal reply says the same
	return o or nil
end
local function join(r, row)
	local num = (row.text or ''):match('^%s*(%^0x%x%x%x%x%x%x%x%x%d+%.)')
	r.lead = num and ('    ' .. num .. '^- ') or nil
	r.plain = row
end
local function take(marker)
	for _, tab in ipairs({ dialogTable, dialogOverflowTable }) do
		for k, v in ipairs(tab) do
			if v.marker == marker and not v.pstfRoll then return table.remove(tab, k), tab, k end
		end
	end
end
local function pstfDlgPlace(r, open)
	local twin = pstfDlgTwin(r, open)
	local new = { text = ' ', marker = r.i, pstfRoll = true }
	local row, tab, k
	if twin and twin ~= 'drop' then row, tab, k = take(twin) end
	if row then
		join(r, row)
		table.insert(tab, k, new)
	elseif twin ~= 'drop' then
		pstfDlgInsert(new)
	end
end
function pstfDlgShown(node, list, plain)
	pstfDlgWrapReport()
	pstfDlg.node = node
	pstfDlg.rows = {}
	local canRoll = false
	local open = { words = {}, seen = {} }
	for _, p in ipairs(plain or {}) do open.words[Infinity_FetchString(p.strref)] = p.i end
	for _, r in ipairs(list) do
		canRoll = canRoll or r.state == 'locked'
		r.obscured = PSTF_DlgObscure(Infinity_FetchString(r.strref))  -- its own words, or dots (dialogue.show_text=0)
		pstfDlg.rows[r.i] = r
		pstfDlgPlace(r, open)
	end
	if #list > 0 then
		-- rows that can only be looked at are no answer: a node with nothing else keeps the engine's Continue button
		if canRoll then hasDialogResponse = 1 end
		buildResponsesList()
		triggerChatboxScroll()
	end
end
-- Another player picks this node's replies (multiplayer): their list in place of our engine's, roll rows included. Nothing here
-- can be rolled or picked; a click on a numbered line stays the vote it is.
function pstfDlgFar(list, numc, txtc)
	local function plain(t) return (((t or ''):gsub('%^0x%x%x%x%x%x%x%x%x', '')):gsub('%^.', '')) end
	local marked = #dialogOverflowTable > 0
	for k = #dialogTable, 1, -1 do
		local t = dialogTable[k]
		local c = not t.pstfRoll and (t.marker ~= nil or t.far) and (t.text or ''):match('^%s*%^0xff(%x%x%x%x%x%x)%d')
		if c then numc = tonumber(c, 16) end  -- the engine's own colour of the numbers
		if t.marker ~= nil then marked = true end
		if t.marker ~= nil or t.far then table.remove(dialogTable, k) end
	end
	dialogOverflowTable = {}
	while #dialogTable > 0 and plain(dialogTable[#dialogTable].text):match('^%s*%d+%.') do table.remove(dialogTable) end
	local said = {}
	for _, r in ipairs(list) do
		if r.n > 0 then said[Infinity_FetchString(r.strref)] = true end
	end
	for i, r in ipairs(list) do
		if r.n > 0 then
			local tag = r.ab and ('^0xff7ad2ff[' .. r.ab .. ']^- ') or ''
			local text = string.format('    ^0xff%06x%d.^- %s^0xff%06x%s^-', numc, r.n, tag, txtc, Infinity_FetchString(r.strref))
			table.insert(dialogTable, { text = text, marker = marked and i or nil, far = r })
		else
			r.obscured = PSTF_DlgObscure(Infinity_FetchString(r.strref))
			if not (pstfDlg.one and said[Infinity_FetchString(r.strref)]) then table.insert(dialogTable, { text = ' ', pstfRoll = true, far = r }) end
		end
	end
	buildResponsesList()
	triggerChatboxScroll()
end
function pstfDlgFailed(i)
	local r = pstfDlg.rows[i]
	if r then
		r.state = 'failed'
		if r.plain then  -- the same words for a low ability: they can still be said
			for _, tab in ipairs({ dialogTable, dialogOverflowTable }) do
				for k, v in ipairs(tab) do
					if v.pstfRoll and v.marker == i then tab[k] = r.plain end
				end
			end
			r.plain, r.lead = nil, nil
			buildResponsesList()
		end
	end
	worldPlayerDialogSelection = 0
end
-- after a won roll: this node's rows again (engine numbering), won replies tagged with their ability
function pstfDlgRebuild(node, list, numc, txtc)
	if node ~= pstfDlg.node then return end
	for k = #dialogTable, 1, -1 do
		if dialogTable[k].marker ~= nil then table.remove(dialogTable, k) end
	end
	dialogOverflowTable = {}
	local open = { words = {}, seen = {} }
	for _, e in ipairs(list) do
		if e.n then
			local words, r = Infinity_FetchString(e.strref), pstfDlg.rows[e.i]
			if e.won then
				open.seen[(r and r.ab or e.won) .. ':' .. words] = true
				open.words[words] = false
			elseif open.words[words] == nil then
				open.words[words] = e.i
			end
		end
	end
	for _, e in ipairs(list) do
		if e.n then
			pstfDlg.rows[e.i] = nil  -- the engine's reply again: clicks go to the engine
			local tag = e.won and ('^0xff7ad2ff[' .. e.won .. ']^- ') or ''
			local text = string.format('    ^0xff%06x%d.^- %s^0xff%06x%s^-', numc, e.n, tag, txtc, Infinity_FetchString(e.strref))
			table.insert(dialogTable, { text = text, marker = e.i })
		end
	end
	for _, e in ipairs(list) do
		local r = not e.n and pstfDlg.rows[e.i]
		if r then
			pstfDlgPlace(r, open)
		end
	end
	hasDialogResponse = 1
	worldPlayerDialogSelection = 0
	buildResponsesList()
	triggerChatboxScroll()
end
-- the glowing die beside the reply under the mouse: item = the die's button, menu = the menu that holds the
-- reply list, listX = that list's area x (the die sits just left of it). One die per dialogue list
-- (dialog_lists.h); vanilla has one, in WORLD_DIALOG at x 226.
function pstfDlgIconOn(item, menu, listX)
	local sel = worldPlayerDialogSelection
	local t = sel and dialogTable[sel]
	if not (t and t.pstfRoll) then return false end
	local r = pstfDlg.rows[t.marker or -1]
	if not r or r.state ~= 'locked' then return false end
	local mx, my = Infinity_GetMousePosition()
	if pstfDlgFakeMouse then mx, my = pstfDlgFakeMouse[1], pstfDlgFakeMouse[2] end  -- tests
	local x, y = Infinity_GetMenuArea(menu or 'WORLD_DIALOG')
	if not y then return false end
	area(item or 'pstfDlgIcon1', (listX or 226) - 38, my - y - 18, 36, 36)
	return true
end
function pstfDlgIconFrame() return math.floor(Infinity_GetClockTicks() / 90) % 8 end

-- the roll panel (modules/rolls/roll_panel.cpp) for one reply row --------------------------------------
function pstfDrOpenRow(i)
	local r = pstfDlg.rows[i]
	if not r then return end
	local node = pstfDlg.node
	pstfDrOpen{ title = pstfTx('roll.check', r.ab), ab = r.ab, kind = 0, stat = r.stat, card = r.card, mod = r.mod, dc = r.dc,
		roll = function() return PSTF_DlgRoll(i) end,
		done = function() PSTF_DlgDone(i) end,
		alive = function() return pstfDlg.node == node and hasDialogResponse ~= nil and hasDialogResponse ~= false end }
end
)LUA";

}  // namespace

std::string DialogueRollLua() { return "`\n" + std::string(kLua) + "\n`\n"; }

}  // namespace pstf::dlgroll
