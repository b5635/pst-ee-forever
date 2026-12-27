// SPDX-License-Identifier: GPL-2.0-or-later
// The read-aloud panel's Lua and menu (narration.h): which journal / bestiary entries are new, and the panel.
#include <string>

namespace pstf::voice {
namespace {

// Panel layout in UI px (the art in tools/make_narration_bams.py has the same numbers).
const char* kLua = R"LUA(
PSTF_NQ = { w = 470, h = 140, pt = 14, lines = 4, textW = 352 }
pstfNq = pstfNq or { key = nil, lines = nil, first = 0 }
pstfNqS = pstfNqS or { cur = false }
local function nqArea(n, x, y, w, h) Infinity_SetArea(n, math.floor(x), math.floor(y), math.floor(w), math.floor(h)) end

-- journal: the engine calls updateJournalEntry for each new entry; BGEE.LUA's onSetGlobal calls it for the Quests tab
function pstfNqJournalWrap(id, recvTime, stateType, chapter, timeStamp)
	pstfNqOrigJournal(id, recvTime, stateType, chapter, timeStamp)
	local world = worldScreen ~= nil and e:GetActiveEngine() == worldScreen
	if not world then pstfNq.loading = (pstfNq.loading or 0) + 1 end  -- a load replays the saved entries
	local q = entryToQuest and entryToQuest[id]
	local title = (q and quests and quests[q] and quests[q].text) or -1
	PSTF_NarrJournal(id, recvTime, stateType, title, world and 1 or 0, Infinity_GetGameTicks(), pstfNqInSetGlobal and 1 or 0)
end
function pstfNqSetGlobalWrap(...)
	pstfNqInSetGlobal = true
	local ok, err = pcall(pstfNqOrigSetGlobal, ...)
	pstfNqInSetGlobal = false
	if not ok then error(err) end
end
function pstfNqHook()
	if updateJournalEntry and updateJournalEntry ~= pstfNqJournalWrap then
		pstfNqOrigJournal = updateJournalEntry
		updateJournalEntry = pstfNqJournalWrap
	end
	if onSetGlobal and onSetGlobal ~= pstfNqSetGlobalWrap then
		pstfNqOrigSetGlobal = onSetGlobal
		onSetGlobal = pstfNqSetGlobalWrap
	end
end

-- bestiary: a creature newly known, or its text changed (a script variable picks the text, as getBestiaryDesc)
function pstfNqBeastText(c)
	if c.global then return c['desc' .. Infinity_GetScriptVarInt(c.global)] end
	return c.desc0
end
function pstfNqBeastImage(c)
	local ref = nil
	if c.iglobal then ref = c['imageKnown' .. Infinity_GetScriptVarInt(c.iglobal)]
	elseif c.global then ref = c['imageKnown' .. Infinity_GetScriptVarInt(c.global)] end
	return ref or c.imageKnown or ''
end
function pstfNqBeastScan(base)
	if not bestiary or not pst then return end
	local seen = {}
	base = base or pstfNq.beast == nil
	for _, c in pairs(bestiary) do
		if c.index and not c.placeholder then
			local text = pst:GetBestiaryKnown(c.index) and pstfNqBeastText(c) or false
			seen[c.index] = text
			if not base and text and pstfNq.beast[c.index] ~= text then
				PSTF_NarrBeast(text, c.name or -1, pstfNqBeastImage(c), pstfNq.beast[c.index] and 'its text changed' or 'new')
			end
		end
	end
	pstfNq.beast = seen
end

-- menu screens and our menus that speak or roll hold the voice
local NQ_MENUS = { 'JOURNAL', 'ITEM_DESCRIPTION', 'SPELL_DESCRIPTION', 'CHARACTER_BIOGRAPHY', 'PSTF_ROLL' }
function pstfNqWorld() return worldScreen ~= nil and e:GetActiveEngine() == worldScreen end
function pstfNqScreenHeld()
	if not pstfNqWorld() then return true end
	for _, m in ipairs(NQ_MENUS) do
		if Infinity_IsMenuOnStack(m) then return true end
	end
	return false
end

-- switched on or off in the options panel: the panel closed, the bestiary as it is now the new baseline
function pstfNqRestart()
	pstfNq.beast, pstfNq.loading, pstfNq.ticks, pstfNq.scanAt = nil, nil, nil, nil
	pstfNqS.cur = false
	if Infinity_IsMenuOnStack('PSTF_NARR') then Infinity_PopMenu('PSTF_NARR') end
end

function pstfNqTick()
	pstfNqHook()
	local held = pstfNqScreenHeld()
	-- a turn-based fight holds the voice and hides the panel (pstfTbc: the turn-based HUD, absent without it); the
	-- fight's own [tbc] hide_journal off keeps the panel up, held
	local tbc = pstfTbc ~= nil and pstfTbc.on == true
	local hide = not (tbc and pstfTbc.hideJournal == false)
	PSTF_NarrScreen(held and 1 or 0, tbc and 1 or 0, hide and 1 or 0)
	local now = Infinity_GetClockTicks()
	if not held and (pstfNq.scanAt or 0) <= now then
		pstfNq.scanAt = now + 500
		local t = Infinity_GetGameTicks()
		-- Infinity_GetGameTicks steps back a little when a menu screen closes (inventory: -240): only a big step is a load
		local back = pstfNq.ticks ~= nil and t < pstfNq.ticks - 100000
		local loaded = pstfNq.loading ~= nil or back
		if loaded then
			PSTF_NarrControl('reset', 'game loaded: ' .. (back and ('world time back ' .. pstfNq.ticks .. ' -> ' .. t) or
				((pstfNq.loading or 0) .. ' saved journal entries replayed')))
			pstfNq.loading = nil
		end
		pstfNq.ticks = t
		pstfNqBeastScan(loaded)
	end
	pstfNqSync()
end

-- the panel is up while an entry is read (or held), on the world screen, not in a dialogue, a cinematic or a fight
-- (NarrQueue::PanelHidden); after the fight it is back as it was and the voice goes on where it stopped
function pstfNqSync()
	local s = pstfNqS
	s.cur, s.kind, s.text, s.title, s.image, s.wait, s.pos, s.len, s.holds, s.paused, s.hidden = PSTF_NarrState()
	local want = s.cur and pstfNqWorld() and not s.hidden and not Infinity_IsMenuOnStack('JOURNAL')
	local on = Infinity_IsMenuOnStack('PSTF_NARR')
	if want and not on then Infinity_PushMenu('PSTF_NARR') elseif on and not want then Infinity_PopMenu('PSTF_NARR') end
	if s.text ~= pstfNq.key then
		pstfNq.key, pstfNq.lines, pstfNq.first, pstfNq.titleText = s.text, nil, 0, nil
	end
end

-- place: dragged by the plate, kept in Baldur.lua ('PST Forever' / 'Narration X|Y'), always on screen
function pstfNqPos()
	local sw, sh = Infinity_GetScreenSize()
	if not pstfNq.x then
		pstfNq.x = tonumber(Infinity_GetINIValue('PST Forever', 'Narration X', -1)) or -1
		pstfNq.y = tonumber(Infinity_GetINIValue('PST Forever', 'Narration Y', -1)) or -1
		if pstfNq.x < 0 then pstfNq.x = (sw - PSTF_NQ.w) / 2 end
		if pstfNq.y < 0 then pstfNq.y = 64 end
	end
	pstfNq.x = math.max(0, math.min(sw - PSTF_NQ.w, pstfNq.x))
	pstfNq.y = math.max(0, math.min(sh - PSTF_NQ.h, pstfNq.y))
	return pstfNq.x, pstfNq.y
end
function pstfNqDrag(dx, dy)
	pstfNqPos()
	pstfNq.x, pstfNq.y = pstfNq.x + dx, pstfNq.y + dy
	pstfNqPos()
	pstfNq.movedAt = Infinity_GetClockTicks()
end
function pstfNqSavePos()
	if not pstfNq.movedAt or Infinity_GetClockTicks() - pstfNq.movedAt < 400 then return end
	pstfNq.movedAt = nil
	Infinity_SetINIValue('PST Forever', 'Narration X', math.floor(pstfNq.x))
	Infinity_SetINIValue('PST Forever', 'Narration Y', math.floor(pstfNq.y))
	PSTF_NarrControl('moved', math.floor(pstfNq.x) .. ',' .. math.floor(pstfNq.y))
end

function pstfNqLayout()
	local s = pstfNqS
	if not s.cur then return false end
	local x, y = pstfNqPos()
	pstfNqSavePos()
	nqArea('pstfNqPlate', x, y, PSTF_NQ.w, PSTF_NQ.h)
	nqArea('pstfNqHandle', x, y, PSTF_NQ.w, PSTF_NQ.h)
	nqArea('pstfNqPic', x + 18, y + 18, 66, 104)
	nqArea('pstfNqBook', x + 14, y + 14, 74, 112)
	nqArea('pstfNqKind', x + 102, y + 12, 190, 16)
	nqArea('pstfNqTitle', x + 102, y + 28, 222, 24)
	for i, n in ipairs({ 'pstfNqPause', 'pstfNqMore', 'pstfNqSkip', 'pstfNqClose' }) do
		nqArea(n, x + 330 + 32 * (i - 1), y + 16, 28, 28)
	end
	nqArea('pstfNqCount', x + 294, y + 18, 32, 24)
	nqArea('pstfNqText', x + 102, y + 62, PSTF_NQ.textW + 4, 66)
	nqArea('pstfNqBarBg', x + 102, y + 130, PSTF_NQ.textW, 3)
	local p = s.len > 0 and math.min(1, s.pos / s.len) or 0
	nqArea('pstfNqBar', x + 102, y + 130, math.max(1, PSTF_NQ.textW * p), 3)
	return true
end

-- text width at a point size (cached), as pstfTextWidth in the HUD: Infinity_GetContentHeight grows only when a line
-- breaks between words; the narrowest one-line width of text .. ' |' is its width + space + bar
pstfNqWidths = {}
local function nqOneLine(t, pt)
	local one = Infinity_GetContentHeight('VOLLKORN', 4000, t, pt, 0)
	local lo, hi = 1, 2400
	while hi - lo > 1 do
		local mid = math.floor((lo + hi) / 2)
		if Infinity_GetContentHeight('VOLLKORN', mid, t, pt, 0) > one then lo = mid else hi = mid end
	end
	return hi
end
function pstfNqWidth(t, pt)
	local key = pt .. '|' .. t
	local w = pstfNqWidths[key]
	if w then return w end
	local cal = pstfNqWidths['#cal' .. pt]
	if not cal then
		local two, three = nqOneLine('| |', pt), nqOneLine('|| |', pt)
		cal = { bar = three - two, space = two - 2 * (three - two) }
		pstfNqWidths['#cal' .. pt] = cal
	end
	w = math.max(1, nqOneLine(t .. ' |', pt) - cal.space - cal.bar)
	pstfNqWidths[key] = w
	return w
end
function pstfNqWrap(text, width, pt)
	local out = {}
	text = string.gsub(text or '', '\r', '')
	for para in (text .. '\n'):gmatch('(.-)\n') do
		local line = ''
		for word in para:gmatch('%S+') do
			local try = line == '' and word or (line .. ' ' .. word)
			if line ~= '' and pstfNqWidth(try, pt) > width then
				table.insert(out, line)
				line = word
			else
				line = try
			end
		end
		if line ~= '' then table.insert(out, line) end
	end
	return out
end
function pstfNqLines()
	if not pstfNq.lines then pstfNq.lines = pstfNqWrap(Infinity_FetchString(pstfNqS.text), PSTF_NQ.textW - 8, PSTF_NQ.pt) end
	return pstfNq.lines
end
function pstfNqFirst()
	local s, lines = pstfNqS, pstfNqLines()
	local p = s.len > 0 and s.pos / s.len or 0
	return PSTF_NarrFirstLine(#lines, PSTF_NQ.lines, p, pstfNq.first or 0)
end
function pstfNqText()
	local lines = pstfNqLines()
	local first = pstfNqFirst()
	local shown = {}
	for i = first + 1, math.min(#lines, first + PSTF_NQ.lines) do table.insert(shown, lines[i]) end
	return table.concat(shown, '\n')
end
function pstfNqCanMore()
	local lines = pstfNqLines()
	return pstfNqFirst() + PSTF_NQ.lines < #lines
end
function pstfNqMore()
	if not pstfNqCanMore() then return end
	pstfNq.first = math.min(#pstfNqLines() - PSTF_NQ.lines, pstfNqFirst() + PSTF_NQ.lines - 1)
	PSTF_NarrControl('lines', 'from line ' .. (pstfNq.first + 1))
end

function pstfNqKind()
	local s = pstfNqS
	local kind = s.kind == 1 and pstfTx('narr.bestiary') or pstfTx('narr.journal')
	local h, why = s.holds, nil
	if bit32.band(h, 1) ~= 0 then why = pstfTx('narr.paused')
	elseif bit32.band(h, 4) ~= 0 then why = pstfTx('narr.wait_fight')
	elseif bit32.band(h, 32) ~= 0 then why = pstfTx('narr.wait_area')
	elseif bit32.band(h, 8 + 128) ~= 0 then why = pstfTx('narr.wait_voice')
	elseif bit32.band(h, 16) ~= 0 then why = pstfTx('narr.waits') end
	return why and pstfTx('narr.kind_why', kind, why) or kind
end
function pstfNqTitle()
	local s = pstfNqS
	if not s.cur then return '' end
	if pstfNq.titleText then return pstfNq.titleText end
	local t = (s.title and s.title >= 0) and Infinity_FetchString(s.title) or ''
	if t == '' then t = s.kind == 1 and pstfTx('narr.bestiary') or pstfTx('narr.journal_entry') end
	if pstfNqWidth(t, 18) > 220 then
		while #t > 1 and pstfNqWidth(t .. '...', 18) > 220 do t = string.sub(t, 1, #t - 1) end
		t = t .. '...'
	end
	pstfNq.titleText = t
	return t
end
function pstfNqHasPic() return pstfNqS.cur and pstfNqS.image ~= nil and pstfNqS.image ~= '' end
function pstfNqCount() return '+' .. tostring(pstfNqS.wait or 0) end
function pstfNqPauseBam() return pstfNqS.paused and 'PFNQPLY' or 'PFNQPAU' end
function pstfNqPauseTip() return pstfNqS.paused and pstfTx('narr.go_on') or pstfTx('narr.pause') end
)LUA";

// Text colours are 0xBBGGRR (the engine's order).
std::string Item(const std::string& kind, const std::string& name, const std::string& enabled, const std::string& body) {
  return "\t" + kind + "\n\t{\n\t\tname \"" + name + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" + enabled + "\"\n" + body + "\t}\n";
}

}  // namespace

std::string NarrationLua(bool journal, bool bestiary) {
  auto b = [](bool v) { return v ? "true" : "false"; };
  std::string m = std::string("`\npstfNqOn = {journal = ") + b(journal) + ", bestiary = " + b(bestiary) + "}\n" + kLua + "`\n";
  const std::string ign = "\t\tignoreEvents\n";
  const std::string on = "pstfNqS.cur";
  m += "menu\n{\n\tname 'PSTF_NARR'\n\talign left top\n\tignoreEsc\n";
  m += Item("button", "pstfNqPlate", "pstfNqLayout()", "\t\tbam \"PFNQPNL\"\n\t\tframe 0\n" + ign);
  m += Item("handle", "pstfNqHandle", on, "\t\tactionDrag \"pstfNqDrag(motionX, motionY)\"\n");
  m += Item("label", "pstfNqPic", "pstfNqHasPic()", "\t\tmosaic lua \"pstfNqS.image\"\n\t\talign center center\n" + ign);
  m += Item("button", "pstfNqBook", on + " and not pstfNqHasPic()", "\t\tbam \"PFNQBOOK\"\n\t\tframe 0\n" + ign);
  m += Item("label", "pstfNqKind", on,
            "\t\ttext lua \"pstfNqKind()\"\n\t\ttext style \"normal\"\n\t\ttext point 12\n\t\ttext align left center\n"
            "\t\ttext color lua \"0x70A0C8\"\n" + ign);
  m += Item("label", "pstfNqTitle", on,
            "\t\ttext lua \"pstfNqTitle()\"\n\t\ttext style \"title\"\n\t\ttext point 18\n\t\ttext align left center\n"
            "\t\ttext color lua \"0xC0DCE8\"\n" + ign);
  m += Item("label", "pstfNqText", on,
            "\t\ttext lua \"pstfNqText()\"\n\t\ttext style \"normal\"\n\t\ttext point 14\n\t\ttext align left top\n"
            "\t\ttext color lua \"0xC2DAE6\"\n" + ign);
  m += Item("label", "pstfNqBarBg", on, "\t\tfill 40 30 20 200\n" + ign);
  m += Item("label", "pstfNqBar", on, "\t\tfill 196 150 84 230\n" + ign);
  m += Item("button", "pstfNqPause", on,
            "\t\tbam lua \"pstfNqPauseBam()\"\n\t\ttooltip lua \"pstfNqPauseTip()\"\n\t\taction \"PSTF_NarrControl('pause', '')\"\n");
  m += Item("button", "pstfNqMore", on,
            "\t\tbam \"PFNQNXT\"\n\t\tgreyscale lua \"not pstfNqCanMore()\"\n\t\ttooltip lua \"pstfTx('narr.next')\"\n\t\taction \"pstfNqMore()\"\n");
  m += Item("button", "pstfNqSkip", on,
            "\t\tbam \"PFNQSKP\"\n\t\ttooltip lua \"pstfTx('narr.skip')\"\n\t\taction \"PSTF_NarrControl('skip', '')\"\n");
  m += Item("button", "pstfNqClose", on,
            "\t\tbam \"PFNQCLS\"\n\t\ttooltip lua \"pstfTx('narr.close')\"\n"
            "\t\taction \"PSTF_NarrControl('close', '')\"\n");
  m += Item("label", "pstfNqCount", on + " and pstfNqS.wait > 0",
            "\t\ttext lua \"pstfNqCount()\"\n\t\ttext style \"normal\"\n\t\ttext point 14\n\t\ttext align center center\n"
            "\t\ttext color lua \"0x78C8F0\"\n\t\ttooltip lua \"pstfTx('narr.waiting')\"\n");
  m += "}\n";
  return m;
}

}  // namespace pstf::voice
