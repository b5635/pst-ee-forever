// SPDX-License-Identifier: GPL-2.0-or-later
// "Wait here instead?" when the game refuses a rest ([menu] wait_instead). Pure: the rules and the menu text.
// The engine's own words for the refusal stay; under them 1 to 4 hours can be passed. Time goes by, nobody rests: no
// hit points, no spells, no rest encounter.
#pragma once
#include <cstdint>
#include <string>

namespace pstf::menu {

constexpr uint32_t kTicksPerHour = 0x1A5E0 / 24;  // a day of CTimerWorld is 108000 ticks (lin 345AE0)
constexpr int kMaxWaitHours = 4;
constexpr uint32_t WaitTicks(int hours) {
  return hours >= 1 && hours <= kMaxWaitHours ? static_cast<uint32_t>(hours) * kTicksPerHour : 0;
}
// CanRestParty's answer when the host has not given this player the right to rest: his to decide, no waiting either.
constexpr uint32_t kRefusedNoPermission = 0xF00492;
// battle: the area's battle counter (above 0 = the engine is in battle; a turn-based fight keeps it up).
constexpr bool MayWait(int battle, bool dialogue, bool cutscene) { return battle <= 0 && !dialogue && !cutscene; }
constexpr bool OfferWait(bool on, uint32_t strref, int battle, bool dialogue, bool cutscene) {
  return on && strref != 0 && strref != kRefusedNoPermission && MayWait(battle, dialogue, cutscene);
}

inline std::string WaitMenu() {
  std::string m = R"LUA(`
pstfWaitRef = 0
-- The engine has just shown why the party can't rest: the bottom message over the world, POPUP_INFO over the other
-- screens. Ours takes its place, with the same words. An inn's refusal (a room) is left alone.
function pstfWaitOffer(ref)
	if storeScreen ~= nil and e:GetActiveEngine() == storeScreen then return 'inn' end
	if Infinity_IsMenuOnStack('PSTF_WAIT') then return 'open' end
	if Infinity_IsMenuOnStack('WORLD_BOTTOM_MESSAGE') then
		dismissBottomMessage()
	elseif Infinity_IsMenuOnStack('POPUP_INFO') then
		Infinity_PopMenu('POPUP_INFO')
	else
		return 'no message'
	end
	pstfWaitRef = ref
	Infinity_PushMenu('PSTF_WAIT')
	return 'shown'
end
pstfWaitPaused = false
function pstfWaitOpen()
	pstfWaitPaused = false
	if worldScreen ~= nil and e:GetActiveEngine() == worldScreen and not worldScreen:CheckIfPaused() then
		worldScreen:TogglePauseGame(true)
		pstfWaitPaused = true
	end
end
function pstfWaitClose()
	if pstfWaitPaused then
		pstfWaitPaused = false
		if worldScreen:CheckIfPaused() then worldScreen:TogglePauseGame(true) end
	end
end
function pstfWaitText() return Infinity_FetchString(pstfWaitRef) end
function pstfWaitHours(n)
	if n == 1 then return pstfTx('menu.wait_hour') end
	return pstfTx('menu.wait_hours', n)
end
function pstfWaitPick(n)
	Infinity_PopMenu('PSTF_WAIT')
	if PSTF_Wait(n) == 1 then
		if n == 1 then Infinity_DisplayString(pstfTx('menu.waited_hour'))
		else Infinity_DisplayString(pstfTx('menu.waited_hours', n)) end
	else
		Infinity_DisplayString(pstfTx('menu.wait_refused'))
	end
end
`
menu
{
	name 'PSTF_WAIT'
	align center center
	modal
	onOpen "pstfWaitOpen()"
	onClose "pstfWaitClose()"
	label
	{
		area 0 0 923 396
		mosaic POPUP2
	}
	label
	{
		area 81 65 204 220
		bam "POPUPIMG"
		sequence 1
	}
	label
	{
		area 334 72 540 108
		text lua "pstfWaitText()"
		text style "label_parchment"
	}
	label
	{
		area 334 184 540 54
		text lua "pstfTx('menu.wait_ask')"
		text style "label_parchment"
	}
)LUA";
  for (int i = 1; i <= kMaxWaitHours; ++i) {
    const std::string n = std::to_string(i);
    m += "\tbutton\n\t{\n\t\tname \"pstfWait" + n + "\"\n\t\tarea " + std::to_string(334 + (i - 1) * 136) +
         " 246 132 46\n\t\tbam widebutt\n\t\ttext lua \"pstfWaitHours(" + n +
         ")\"\n\t\ttext style \"button\"\n\t\taction \"pstfWaitPick(" + n + ")\"\n\t}\n";
  }
  m += R"LUA(	button
	{
		area 706 320 170 54
		bam widebutt
		text "CANCEL_BUTTON"
		text style "button"
		action "Infinity_PopMenu('PSTF_WAIT')"
	}
}
)LUA";
  return m;
}

}  // namespace pstf::menu
