// SPDX-License-Identifier: GPL-2.0-or-later
// Which text is on screen, and when its voice starts and stops (runs in the engine's Lua, every frame).
#include "modules/voice/text_voice.h"

namespace pstf::voice {
namespace {

const char* kLua = R"LUA(
pstfTv = pstfTv or {key = nil, ref = nil, untilMs = 0, startMs = 0, manual = false, has = {}}
-- a strref with audio installed? (asked per row and frame: remembered)
function pstfTvKnown(ref)
	if type(ref) ~= 'number' then return false end
	local h = pstfTv.has[ref]
	if h == nil then h = PSTF_TextVoiceHas(ref) pstfTv.has[ref] = h end
	return h
end
function pstfTvPlaying() return pstfTv.ref ~= nil and Infinity_GetClockTicks() < pstfTv.untilMs end
function pstfTvStop(why)
	if pstfTvPlaying() then PSTF_TextVoiceStop(pstfTv.ref, why or '') end
	pstfTv.ref, pstfTv.untilMs = nil, 0
end
function pstfTvPlay(ref, what)
	pstfTvStop('another text')
	if not pstfTvKnown(ref) then return end
	local ms = PSTF_TextVoice(ref, what)
	if ms > 0 then
		pstfTv.ref, pstfTv.startMs = ref, Infinity_GetClockTicks()
		pstfTv.untilMs = pstfTv.startMs + ms
	end
end
-- the strref of the text the bestiary shows (as getBestiaryDesc: a script variable picks the variant)
function pstfTvBeast()
	local c = bestiary and bestiary[selectedBestiaryCreature]
	if not c then return nil end
	if c.global then return c['desc' .. Infinity_GetScriptVarInt(c.global)] end
	return c.desc0
end
-- the entry a quest shows (as getEntryText: the newest one), nil when the list hides the quest
function pstfTvQuest()
	local q = quests and quests[selectedQuest]
	if not q or q.stateType ~= currentQuestType or not q.entries then return nil end
	local entry = q.entries[#q.entries]
	return entry and entry.id
end
-- what is on screen now -> kind, strref (nil: nothing that plays by itself)
function pstfTvShown()
	if Infinity_IsMenuOnStack('SPELL_DESCRIPTION') then
		return 'spell', currentSpell and currentSpell.description
	end
	if Infinity_IsMenuOnStack('ITEM_DESCRIPTION') then
		local i = itemDesc and itemDesc.item
		return 'item', i and i.res and PSTF_ItemDescription(i.res, i.identified)
	end
	-- the record screen's Biography window (the engine has one fixed strref per party member)
	if Infinity_IsMenuOnStack('CHARACTER_BIOGRAPHY') then
		local c = characters and characters[currentID]
		return 'bio', c and c.biography
	end
	if Infinity_IsMenuOnStack('JOURNAL') then
		-- Book of Torment's New journal style shows its bestiary as a menu of its own over JOURNAL_NEW and leaves
		-- journalMode as it was (its other pages' buttons close that menu)
		if Infinity_IsMenuOnStack('JOURNAL_NEW_BESTIARY') then return 'beast', pstfTvBeast() end
		if journalMode == const.JOURNAL_MODE_QUESTS then return 'quest', pstfTvQuest() end
		if journalMode == const.JOURNAL_MODE_BESTIARY then return 'beast', pstfTvBeast() end
		return 'journal', nil
	end
	return nil, nil
end
-- the options panel: one kind on or off while the game runs (off: what is being said now stops too)
function pstfTvSet(kind, on)
	pstfTvOn[kind] = on
	if not on then pstfTvStop('switched off') end
end
function pstfTvTick()
	local kind, ref = pstfTvShown()
	if type(ref) ~= 'number' then ref = nil end
	local key = kind and (kind .. ':' .. tostring(ref)) or nil
	if key == pstfTv.key then return end
	pstfTv.key = key
	pstfTvStop(kind or 'screen closed')
	if ref and pstfTvOn[kind] then pstfTvPlay(ref, kind) end
end
-- a click on the quest / creature already shown: say it again, unless it is still being said
function pstfTvAgain()
	local kind, ref = pstfTvShown()
	if not ref or not pstfTvOn[kind] or pstfTvPlaying() then return end
	if pstfTv.key == kind .. ':' .. tostring(ref) then pstfTvPlay(ref, kind) end
end
-- journal: a click on an entry or its speaker plays it, a second click stops it
function pstfTvEntry(row)
	local entry = journalDisplay and journalDisplay[row]
	return entry and entry.text
end
function pstfTvHas(row)
	return pstfTvOn.journal and getJournalEntryEnabled(row) and pstfTvKnown(pstfTvEntry(row))
end
function pstfTvJournal(row)
	local ref = pstfTvEntry(row)
	if not pstfTvOn.journal or not pstfTvKnown(ref) then return end
	if pstfTv.ref == ref and pstfTvPlaying() then pstfTvStop('clicked again') return end
	pstfTvPlay(ref, 'journal')
end
-- speaker picture: 0 silent, 1..3 sound waves while its entry plays
function pstfTvFrame(row)
	if pstfTv.ref == nil or pstfTv.ref ~= pstfTvEntry(row) or not pstfTvPlaying() then return 0 end
	return 1 + math.floor((Infinity_GetClockTicks() - pstfTv.startMs) / 220) % 3
end
)LUA";

}  // namespace

std::string TextVoiceLua(const TextVoiceOptions& o) {
  auto b = [](bool v) { return v ? "true" : "false"; };
  return std::string("`\npstfTvOn = {quest = ") + b(o.quests) + ", journal = " + b(o.journal) + ", beast = " + b(o.bestiary) +
         ", item = " + b(o.items) + ", spell = " + b(o.spells) + ", bio = " + b(o.biography) + "}" + kLua + "`\n";
}

}  // namespace pstf::voice
