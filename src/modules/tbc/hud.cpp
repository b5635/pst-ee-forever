// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/tbc/hud.h"
#include "modules/tbc/save_banner.h"
#include "modules/tbc/combat_text.h"
#include "modules/tbc/init_dice.h"
#include "modules/tbc/ui_layout.h"
#include "modules/tbc/weapon_actions.h"
#include "core/text_en.h"

#include <cmath>
#include <cstdio>

namespace pstf::tbc {
namespace {

// Lua helpers, run once when the menu text is parsed (inline `...` chunk, as UI.MENU does).
// Card sizes follow the bestiary art (316 x 492 in the journal).
const char* kLua = R"LUA(
pstfTbc = { on = false, cards = {}, dots = {}, rdots = {} }
pstfTbcOpen = false
pstfBest = nil
function pstfBestImage(idx)
	if idx == nil or idx < 0 then return nil end
	if not pstfBest then
		pstfBest = {}
		for _, v in pairs(bestiary or {}) do
			if v.index then pstfBest[v.index] = v end
		end
	end
	local c = pstfBest[idx]
	if not c then return nil end
	local ref = nil
	if c.iglobal then
		ref = c['imageKnown' .. Infinity_GetScriptVarInt(c.iglobal)]
	elseif c.global then
		ref = c['imageKnown' .. Infinity_GetScriptVarInt(c.global)]
	end
	return ref or c.imageKnown
end
-- Turn-based: a portrait click selects only the party member whose turn it is, or one who acts at the same time
-- (pstfTbc.sw: the DLL hands the orders over). On a menu screen the engine shows that one's page.
if Infinity_OnPortraitLClick and not pstfOrigPortraitL then
	pstfOrigPortraitL = Infinity_OnPortraitLClick
	Infinity_OnPortraitLClick = function(n)
		if pstfTbc.on and (n ~= pstfTbc.slot or pstfTbc.locked or pstfTbc.busy) then
			if not (pstfTbc.sw and pstfTbc.sw[n]) then return end
			if e:GetActiveEngine() == worldScreen then return PSTF_TurnSwitch(PSTF_PartyId(n)) end
		end
		return pstfOrigPortraitL(n)
	end
end
-- Our menus are on the stack exactly when they belong there (called every frame by the DLL): the hotbar,
-- portrait column and status icons with the bottom bar, the fight overlay on the world screen. An
-- engine bar pushed again (back from the inventory...) goes over ours, so ours are pushed again on top.
-- -> true when it pushed the menu (it is now the top one)
function pstfMenuSync(name, want, top)
	local on = Infinity_IsMenuOnStack(name)
	if on and (not want or top) then Infinity_PopMenu(name) on = false end
	if want and not on then Infinity_PushMenu(name) return true end
	return false
end
function pstfHudGuard()
	pstfJournalWatch()
	if pstfHudRaising then pstfHudAfterOpen() end
	local bar = Infinity_IsMenuOnStack('WORLD_ACTIONBAR_LEFT') and true or false
	local world = e:GetActiveEngine() == worldScreen
	if optionsScreen and e:GetActiveEngine() == optionsScreen then bar = false end
	pstfMenuSync('PSTF_PORTRAITS', bar and pstfBg3)
	-- (the classic layout keeps it up out of fights too: the combat mode button lives in it)
	pstfMenuSync('PSTF_BAR', bar and (pstfBg3 or world))
	pstfMenuSync('PSTF_STATUS', bar)
	pstfMenuSync('PSTF_TBC', pstfTbc.on and world)
	local pushed = false
	if pstfSvGuard then pushed = pstfSvGuard(world) or pushed end
	if pstfCtGuard then pushed = pstfCtGuard(world) or pushed end
	if pstfIniGuard then pushed = pstfIniGuard(world) or pushed end
	if pstfFallGuard and PSTF_FALLS then pushed = pstfFallGuard(world) or pushed end
	-- the HUD stays over the world's text: the fight overlay (initiative portraits, round title), then the hover
	-- card (its health bar) and status icons on top of everything, above combat text and save banners
	if pushed and pstfTbc.on and world then
		pstfMenuSync('PSTF_TBC', true, true)
		-- a falling dead card goes over the row's panel
		for k = 1, (PSTF_FALLS or 0) do if pstfFallOn(k) then pstfMenuSync('PSTF_CFALL' .. k, true, true) end end
	end
	if pushed and bar then pstfMenuSync('PSTF_STATUS', true, true) end
end
-- WORLD_ACTIONBAR_LEFT's onOpen: it was just pushed, so ours go on top of it again.
function pstfHudRaise()
	pstfHudRaising = true
end
function pstfHudAfterOpen()
	if not pstfHudRaising then return end
	pstfHudRaising = false
	pstfMenuSync('PSTF_PORTRAITS', pstfBg3, true)
	pstfMenuSync('PSTF_BAR', true, true)
	pstfMenuSync('PSTF_STATUS', true, true)
end
-- while the initiative dice are out the portraits wait (init_dice.h)
-- c.wait: a face that comes in on one of the next frames (card_fx.h CardEntrance)
function pstfCard(i)
	local c = pstfTbc.on and not pstfTbc.ini and pstfTbc.cards[i] or nil
	return c and not c.wait and c or nil
end
-- a dying card is drawn by its fall menu (PSTF_CFALLk), the row keeps only its gap
function pstfCardOn(i) local c = pstfCard(i) return c ~= nil and not c.dying end
function pstfCardGrey(i) local c = pstfCard(i) return c ~= nil and c.grey and not c.dying end
function pstfStripOn() return pstfTbc.on and not pstfTbc.ini and #pstfTbc.cards > 0 end
function pstfCardBarF(i) local c = pstfCard(i) return c ~= nil and c.active and not c.dying and not c.foe end
function pstfCardBarE(i) local c = pstfCard(i) return c ~= nil and c.active and not c.dying and c.foe end
function pstfCardImage(i)
	local c = pstfCard(i)
	if not c then return '' end
	if c.img == nil then c.img = c.pic ~= '' and c.pic or pstfBestImage(c.best) or false end
	return c.img or ''
end
function pstfCardHasImage(i) return pstfCardImage(i) ~= '' end
function pstfCardName(i)
	local c = pstfCard(i)
	if not c then return '' end
	if c.name and c.name >= 0 then return Infinity_FetchString(c.name) end
	return c.str or ''
end
function pstfCardActive(i) local c = pstfCard(i) return c ~= nil and c.active and not c.dying end
function pstfCardFoe(i) local c = pstfCard(i) return c ~= nil and c.foe and not c.dying end
function pstfCardReady(i) local c = pstfCard(i) return c ~= nil and c.ready and not c.active and not c.dying end
function pstfCardFriend(i) local c = pstfCard(i) return c ~= nil and not c.foe and not c.dying end
function pstfCardDone(i) local c = pstfCard(i) return c ~= nil and c.dim and not c.dying end
-- the falling dead cards: pstfTbc.falls[k] = {i = card index, x, y, w, h, a}, set by pstfTbcLayout
function pstfFall(k) local f = pstfTbc.on and pstfTbc.falls and pstfTbc.falls[k] or nil return f end
function pstfFallOn(k) return pstfFall(k) ~= nil end
function pstfFallCard(k) local f = pstfFall(k) return f and pstfTbc.cards[f.i] or nil end
function pstfFallAlpha(k) local f = pstfFall(k) return f and f.a or 0 end
function pstfFallWhole(k) local f = pstfFall(k) return f ~= nil and f.a >= 0.999 end  -- still standing: not falling yet
function pstfFallImage(k) local f = pstfFall(k) return f and pstfCardImage(f.i) or '' end
function pstfFallHasImage(k) return pstfFallImage(k) ~= '' end
function pstfFallFoe(k) local c = pstfFallCard(k) return c ~= nil and c.foe end
function pstfFallFriend(k) local c = pstfFallCard(k) return c ~= nil and not c.foe end
function pstfFallGuard(world)
	local pushed = false
	for k = 1, PSTF_FALLS do
		pushed = pstfMenuSync('PSTF_CFALL' .. k, world and pstfFallOn(k)) or pushed
	end
	return pushed
end
function pstfActiveName()
	local who, n = '', 0
	for i, c in ipairs(pstfTbc.cards) do
		if c.active then
			n = n + 1
			if who == '' then who = pstfCardName(i) end
		end
	end
	if n > 1 then who = who .. ' x' .. n end -- a swarm acts (swarm.h): one kind, so one name
	return who
end
function pstfTitle()
	if not pstfTbc.on or pstfTbc.ini then return '' end
	local who = pstfActiveName()
	if not pstfRoundTitle then return '' end -- [tbc] round_title
	if who == '' then return pstfTx('tbc.round', pstfTbc.round) end
	return pstfTx('tbc.round_who', pstfTbc.round, who)
end
function pstfParty() return pstfTbc.on and pstfTbc.party end
function pstfMoveText()
	return pstfTx('tbc.move_ft', math.floor(pstfTbc.move + 0.5), math.floor(pstfTbc.maxMove + 0.5))
end
function pstfActionText()
	if pstfTbc.acting or pstfTbc.busy then return pstfTx('tbc.action_busy') end
	if pstfTbc.used then return pstfTx('tbc.action_none') end
	return pstfTx('tbc.action_free')
end
function pstfWorking() return pstfTbc.acting or pstfTbc.busy end
function pstfActionFree() return pstfParty() and not pstfTbc.used and not pstfWorking() end
function pstfActionGone() return pstfParty() and (pstfTbc.used or pstfWorking()) and true or false end
function pstfEndTurnOff() return pstfTbc.canEnd == false end
function pstfAttacksOn() return pstfParty() and (pstfTbc.atk or -1) >= 0 and (pstfTbc.acting or not pstfTbc.used) end
function pstfAttacksText() return pstfTx('tbc.attacks', pstfTbc.atk or 0) end
function pstfFloat(i) return pstfTbc.on and pstfTbc.floats and pstfTbc.floats[i] or nil end
function pstfFloatOn(i) return pstfFloat(i) ~= nil end
)LUA"  // two pieces: MSVC takes at most 16380 characters in one (tests/tools/test_string_literals.py)
R"LUA(function pstfFloatText(i) local f = pstfFloat(i) return f and f.t or '' end
-- a card of the group that acts now takes the orders; any other one is only shown
function pstfCardClick(i)
	local c = pstfCard(i)
	if not c then return end
	if c.sw and PSTF_TurnSwitch(c.id) then return end
	if PSTF_CenterOn then PSTF_CenterOn(c.id) end
end
function pstfActionReady() return pstfParty() and not pstfTbc.used and not pstfTbc.busy end
-- turn strip icons (tools/make_hud_bams.py): green gem = action available, turning hourglass = in progress,
-- red gem = no action left; the bars' fill BAMs hold one frame per 2 % (frame 0..50), so the texture never stretches
function pstfActWaitOn() return pstfParty() and pstfWorking() == true end
function pstfActNoOn() return pstfParty() and pstfTbc.used and not pstfWorking() end
function pstfHourglassFrame() return math.floor(Infinity_GetClockTicks() / 85) % 24 end
function pstfShareFrame(v, max)
	if not max or max <= 0 then return 0 end
	local f = math.floor(math.max(0, math.min(1, v / max)) * 50 + 0.5)
	if f == 0 and v > 0 then f = 1 end
	return f
end
function pstfMoveFrame() return pstfShareFrame(pstfTbc.move or 0, pstfTbc.maxMove) end
function pstfHovHpFrame() return pstfShareFrame(pstfHov.hp or 0, pstfHov.max) end
function pstfActionUsed() return pstfParty() and pstfTbc.used end
function pstfDotOn(i) return pstfTbc.on and pstfTbc.dots[2 * i] ~= nil end
function pstfRDotOn(i) return pstfTbc.on and pstfTbc.rdots[2 * i] ~= nil end
function pstfPathLabelOn() return pstfTbc.on and ((pstfTbc.pathFt or 0) > 0 or pstfTbc.far) and (pstfTbc.lx or -1) >= 0 end
function pstfPathText()
	if pstfTbc.far then return pstfTx('tbc.too_far') end
	return pstfTx('tbc.path_ft', pstfTbc.pathFt or 0)
end
-- BGR: ivory while the feet last, red past them
function pstfPathColor()
	if pstfTbc.far or (pstfTbc.pathFt or 0) > (pstfTbc.move or 0) + 0.5 then return 0x5A5CF0 end
	return 0xC4E2F2
end
function pstfPathAooOn() return pstfPathLabelOn() and pstfTbc.aoo end
function pstfMsgOn() return pstfTbc.on and (pstfTbc.msg or '') ~= '' end
function pstfMsg() return pstfTbc.msg or '' end
local function area(name, x, y, w, h) Infinity_SetArea(name, x, y, w, h) end
function pstfTbcLayout()
	if not pstfTbc.on then return end
	local sw, sh = Infinity_GetScreenSize()
	local n = #pstfTbc.cards
	if n > PSTF_CARDS then n = PSTF_CARDS end
	-- BG3 turn order (card_fx.h): no panel behind the cards (a gap shows the world), bronze scrollwork at the row's
	-- ends; the active card larger (c.big grows it, 0 .. 1) with an ivory frame, a bar in its side's colour along the
	-- bottom and a small ivory pointer under it;
	-- damage fills a card red from the bottom; statuses in rows of 3 under each card. A dead card's place
	-- (c.slot: 1 .. 0) closes after it has fallen (its fall menu draws it, pstfTbc.falls).
	local cw, ch, aw, ah, gap = 54, 84, 70, 109, 6
	local isz, igap, iper = PSTF_CARD_PX, 3, 3
	local total = 0
	for i = 1, n do
		local c = pstfTbc.cards[i]
		local b = c.big or (c.active and 1 or 0)
		total = total + (math.floor(cw + (aw - cw) * b + 0.5) + gap) * (c.dying and c.slot or 1)
	end
	local x = math.floor((sw - total + gap) / 2 + 0.5)
	local left = x
	local y = 8
	local bottom = y + ch
	local falls, nf = {}, 0
	for i = 1, PSTF_CARDS do
		local c = i <= n and pstfTbc.cards[i] or nil
		if c then
			local b = c.big or (c.active and 1 or 0)
			local w, h = math.floor(cw + (aw - cw) * b + 0.5), math.floor(ch + (ah - ch) * b + 0.5)
			local adv = (w + gap) * (c.dying and c.slot or 1)
			local cx = math.floor(x + (adv - w - gap) / 2 + 0.5)  -- centred in what is left of its place
			if c.dying then
				if nf < PSTF_FALLS and c.da > 0 then
					nf = nf + 1
					falls[nf] = {i = i, x = cx, y = y + math.floor(c.fall * h + 0.5), w = w, h = h, a = c.da}
				end
			else
				area('pstfCardFrame' .. i, cx - 2, y - 2, w + 4, h + 4)
				area('pstfCardRimF' .. i, cx - 2, y - 2, w + 4, h + 4)
				area('pstfCardRimE' .. i, cx - 2, y - 2, w + 4, h + 4)
				area('pstfCardRimR' .. i, cx - 2, y - 2, w + 4, h + 4)
				area('pstfCardBgF' .. i, cx, y, w, h)
				area('pstfCardBgE' .. i, cx, y, w, h)
				area('pstfCardImg' .. i, cx, y, w, h)
				area('pstfCardTxt' .. i, cx + 2, y + 2, w - 4, h - 12)
				area('pstfCardDim' .. i, cx, y, w, h)
				area('pstfCardGrey' .. i, cx, y, w, h)
				area('pstfCardBtn' .. i, cx, y, w, h)
				area('pstfCardBarF' .. i, cx, y + h - 4, w, 4)
				area('pstfCardBarE' .. i, cx, y + h - 4, w, 4)
				area('pstfCardTri' .. i, cx + math.floor(w / 2) - 6, y + h + 3, 12, 7)
				local rh = math.floor(h * (c.red or 0) + 0.5)
				if rh > 0 then area('pstfCardRed' .. i, cx, y + h - rh, w, rh) else area('pstfCardRed' .. i, cx, y + h, w, 0) end
				-- statuses: rows of 3 centred under the card (under the pointer for the active one)
				local iy = y + h + (c.active and 12 or 4)
				local k = #(c.st or {})
				if k > PSTF_CARD_ICONS then k = PSTF_CARD_ICONS end
				for j = 1, PSTF_CARD_ICONS do
					if j <= k then
						local col, row = (j - 1) % iper, math.floor((j - 1) / iper)
						local inrow = math.min(iper, k - row * iper)
						local rw = inrow * isz + (inrow - 1) * igap
						local ix = cx + math.floor((w - rw) / 2) + col * (isz + igap)
						pstfPlaceIcon(100 + i, j, ix, iy + row * (isz + igap), isz)
						bottom = math.max(bottom, iy + row * (isz + igap) + isz)
					else
						pstfPlaceIcon(100 + i, j, -100, -100, isz)
					end
				end
				bottom = math.max(bottom, y + h + (c.active and 10 or 0))
			end
			x = x + adv
		else
			for j = 1, PSTF_CARD_ICONS do pstfPlaceIcon(100 + i, j, -100, -100, isz) end
		end
	end
	pstfTbc.falls = falls
	-- scrollwork past both ends of the row
	local right = x - gap
	area('pstfStripL', left - 7 - 40, y - 7, 44, 44)
	area('pstfStripR', right + 7 - 4, y - 7, 44, 44)
	for k = 1, PSTF_FALLS do
		local f = falls[k]
		if f then
			area('pstfFallRimF' .. k, f.x - 2, f.y - 2, f.w + 4, f.h + 4)
			area('pstfFallRimE' .. k, f.x - 2, f.y - 2, f.w + 4, f.h + 4)
			area('pstfFallBg' .. k, f.x, f.y, f.w, f.h)
			area('pstfFallImg' .. k, f.x, f.y, f.w, f.h)
			local c = pstfTbc.cards[f.i]
			local rh = math.max(1, math.floor(f.h * (c.red or 1) + 0.5))
			area('pstfFallRed' .. k, f.x, f.y + f.h - rh, f.w, rh)
			area('pstfFallRim' .. k, f.x - 2, f.y - 2, f.w + 4, f.h + 4)
		end
	end
	pstfStripBottom = bottom
	pstfStripAt = {left, right}
	area('pstfTitle', 0, bottom + 6, sw, 22)
	for i = 1, PSTF_FLOATS do
		local f = pstfFloat(i)
		if f then area('pstfFloat' .. i, f.x - 80, f.y - 11, 160, 22) end
	end
	area('pstfMsg', 0, sh - 85 - (pstfBg3 and 32 or 160), sw, 22)
	if pstfPathLabelOn() then area('pstfPathLabel', pstfTbc.lx - 60, pstfTbc.ly - 36, 120, 24) end
	if pstfPathAooOn() then area('pstfPathAoo', pstfTbc.lx - 160, pstfTbc.ly - 58, 320, 20) end  -- above the distance, off the line's end
	if PSTF_DiceRect then  -- (camera_action reads the box's place in pstfBarLayout)
		pstfDiceAt = {PSTF_DiceRect(sw, sh, pstfBg3 and 1 or 0, not pstfBg3 and pstfBarTopY or sh - 85)}
	end
	pstfBarLayout(sw, sh)
	-- attack die: above the bottom bar's left end, right of the portrait column (attack_die.h DiePanelRect)
	local barTop = sh - 85
	if not pstfBg3 and pstfBarTopY then barTop = pstfBarTopY end
	if not PSTF_DiceRect then return end
	local dx, dy, dw, dh, box, cx, cy, tx = PSTF_DiceRect(sw, sh, pstfBg3 and 1 or 0, barTop)
	area('pstfDiceRim', dx - 1, dy - 1, dw + 2, dh + 2)
	area('pstfDiceBg', dx, dy, dw, dh)
	area('pstfDiceTitle', dx + 8, dy + 3, dw - 16, 18)
	local r = math.floor(box * 52 / 150 * 1.14 + 0.5)
	area('pstfDiceDie', cx - r, cy - r, 2 * r, 2 * r)
	pstfDiceCx, pstfDiceCy, pstfDiceBox = cx, cy, box
	-- the equation's row centred on the die's centre, the verdict under it
	area('pstfDiceSum', tx, cy - 15, dx + dw - 8 - tx, 30)
	area('pstfDiceResult', tx, cy + 17, dx + dw - 8 - tx, 20)
end
function pstfName(ref, str)
	if ref and ref >= 0 then return Infinity_FetchString(ref) end
	return str or ''
end
function pstfDiceTitle()
	return pstfTx('tbc.dice_attacks', pstfName(pstfTbc.dact, pstfTbc.dastr), pstfName(pstfTbc.dtgt, pstfTbc.dtstr))
end
function pstfDiceOn() return pstfTbc.on and pstfTbc.dice end
function pstfDiceLanded() return pstfDiceOn() and pstfTbc.dlanded end
-- BGR: gold critical hit, blood red critical miss, ivory hit, ash grey miss
function pstfDiceColor()
	local l = pstfTbc.dlook or 0
	if l == 1 then return 0x5AD6FF end
	if l == 2 then return 0x3440E2 end
	if pstfTbc.dgood then return 0xC8E2EC end
	return 0x8C96A0
end
-- the die item: the GL d20 (attack_die.h, light brown / gold / red), the PFD20 BAM when GL is unavailable
function pstfDiceDieFrame()
	if PSTF_AttackDieDraw and pstfDiceCx then
		local sw, sh = Infinity_GetScreenSize()
		if PSTF_AttackDieDraw(pstfDiceCx, pstfDiceCy, pstfDiceBox or 126, sw, sh) == 1 then return 174 end
	end
	if PSTF_AttackDieFrame then return PSTF_AttackDieFrame() end
	return 174
end
)LUA";

// The journal/bestiary watch ([tbc] hide_journal): a chunk of its own, kLua is at the string-literal limit.
const char* kLuaJournal = R"LUA(
-- The journal and bestiary popups (vanilla JOURNAL, Book of Torment's JOURNAL_NEW family) cover the fight HUD:
-- while a turn-based fight runs ([tbc] hide_journal) they step out of the way. The journal button is a toggle on
-- the engine's left panel: when the journal is the engine's screen (the button opened it) one more click closes
-- it the engine's own way, screen and every menu over it -- popping the menus alone leaves the engine screen up,
-- a black frozen screen with the fight paused for good. A menu-only journal is popped. Everything hidden is
-- remembered (pstfJournalHidden, the order found) and comes back when the fight ends or the option goes off:
-- the journal button again plus the tabs over it, or the menus pushed back bottom first for a menu-only hide.
local PSTF_JOURNAL_MENUS = {'JOURNAL_NEW_BESTIARY', 'JOURNAL_NEW_MODE', 'JOURNAL_NEW_ORIGINAL', 'JOURNAL_ORIGINAL', 'JOURNAL_NEW', 'JOURNAL'}
pstfJournalHidden = nil
pstfJournalScreen = nil
function pstfJournalWatch()
	if pstfTbc.on and pstfTbc.hideJournal and #pstfTbc.cards > 0 then
		local up = {}
		for _, name in ipairs(PSTF_JOURNAL_MENUS) do
			if Infinity_IsMenuOnStack(name) then table.insert(up, name) end
		end
		if #up > 0 then
			if not pstfJournalHidden then
				pstfJournalHidden = up
				pstfJournalScreen = e:GetActiveEngine() ~= e:GetEngineWorld()
			else
				for _, name in ipairs(up) do
					local known = false
					for _, v in ipairs(pstfJournalHidden) do
						if v == name then known = true end
					end
					if not known then table.insert(pstfJournalHidden, name) end
				end
			end
			-- the toggle click only while the journal screen is really up: the button toggles, so a click with the
			-- world screen already back (a menu-only journal opened later in the fight, or a close that has not
			-- landed yet) would open the journal instead of closing it; menus over the world are popped
			if e:GetActiveEngine() ~= e:GetEngineWorld() then
				e:GetActiveEngine():OnLeftPanelButtonClick(2)
			else
				for _, name in ipairs(up) do Infinity_PopMenu(name) end
			end
			if PSTF_Note then PSTF_Note('hud: journal/bestiary hidden while the fight runs: ' .. table.concat(pstfJournalHidden, ', ')) end
		end
	elseif pstfJournalHidden then
		-- back only on the world screen: the fight can end with another screen up (inventory, a load, death), and
		-- the journal button there would open the journal over it; it waits until the world is back
		if e:GetActiveEngine() ~= e:GetEngineWorld() then return end
		if pstfJournalScreen then
			e:GetActiveEngine():OnLeftPanelButtonClick(2)  -- the engine opens the journal screen again, book and skin with it
			for k = #pstfJournalHidden, 1, -1 do  -- then the tabs over it, bottom first
				local name = pstfJournalHidden[k]
				if name ~= 'JOURNAL' and name ~= 'JOURNAL_NEW' and name ~= 'JOURNAL_ORIGINAL' then
					Infinity_PushMenu(name)
				end
			end
		else
			for k = #pstfJournalHidden, 1, -1 do Infinity_PushMenu(pstfJournalHidden[k]) end
		end
		if PSTF_Note then PSTF_Note('hud: journal/bestiary back after the fight: ' .. table.concat(pstfJournalHidden, ', ')) end
		pstfJournalHidden, pstfJournalScreen = nil, nil
	end
end
)LUA";

const char* kLuaBar = R"LUA(
-- BG3 hotbar: the turn-based moves, then all weapons, spells, quick items and abilities of the active
-- party member (in a fight) or of the selection (out of one, with the BG3 layout), from the engine's
-- own action bar states. With the BG3 layout it shows a page (2 rows) at a time, paged with the arrows.
pstfBar = {}
pstfBarT = 0
pstfBarPage = 1
pstfBarOwner = nil
pstfBarRows = {{'Weapons', 'ACTIONBAR_STATE_WEAPONS'}, {'Spells', 'ACTIONBAR_STATE_SPELLS'},
	{'Items', 'ACTIONBAR_STATE_ITEMS'}, {'Abilities', 'ACTIONBAR_STATE_SPECIAL_ABILITES'}}
-- Turn-based maneuvers (maneuvers.h): usable states come from C++ as pstfMv every frame of a fight,
-- out of one as the bar is collected (PSTF_MovesNow): there they show greyed out.
-- The hotbar leaves out the engine's own Guard button: Block replaces it.
pstfMv = pstfMv or {}
-- Hover shows the name; right-click opens the description (pstfMoveDesc, PSTF_DESC), written as the game's
-- own spell and item descriptions are, by the 2nd Edition rules the maneuvers follow (maneuvers.h).
pstfMoves = {
	{id = 'run', icon = 'PFSPRINT', tip = pstfTx('move.run'), desc = pstfTx('move.run_desc')},
	{id = 'withdraw', icon = 'PFWITHDR', tip = pstfTx('move.withdraw'), desc = pstfTx('move.withdraw_desc')},
	{id = 'trip', icon = 'PFTRIP', tip = pstfTx('move.trip'), desc = pstfTx('move.trip_desc')},
	{id = 'block', icon = 'PFBLOCK', tip = pstfTx('move.block'), desc = pstfTx('move.block_desc')},
	{id = 'turn', icon = 'PFTURN', tip = pstfTx('move.turn')},  -- the game has the name (dialog.tlk 106520) but no description: none
}
-- Weapon actions (weapon_actions.h): what the weapon in hand can do comes from C++ as pstfMv.acts, with the uses left in
-- pstfMv.left; the button works as a maneuver's.
local function pstfAct(id, icon, name, text)
	return {id = id, icon = icon, tip = name, act = true, desc = name .. '\n\n' .. pstfTx('move.act_head') .. '\n\n' .. text}
end
-- the description panel of a maneuver (right-click on its hotbar button)
pstfDesc = {icon = '', name = '', text = ''}
function pstfMoveDesc(m)
	if not m.desc then return end
	local name, rest = string.match(m.desc, '^([^\n]*)\n\n(.*)$')
	pstfDesc = {icon = m.icon, name = name or m.tip, text = rest or m.desc}
	Infinity_PushMenu('PSTF_DESC')
end
-- The words of the engine's own Guard button tooltip (dialog.tlk, so in the game's language): tbc.guard_match, "|" between
local pstfGuardWords = {}
for w in string.gmatch(pstfTx('tbc.guard_match'), '[^|]+') do table.insert(pstfGuardWords, w) end
local function isGuard(tip)
	if type(tip) ~= 'string' then return false end
	for _, w in ipairs(pstfGuardWords) do
		if string.find(tip, w, 1, true) ~= nil then return true end
	end
	return false
end
local function iconSize(icon)
	if PSTF_IconSize then
		local w, h = PSTF_IconSize(icon)
		if w and w > 0 and h and h > 0 then return w, h end
	end
	return 32, 32
end
function pstfBarCollect()
	local bar, engineBar = {}, {}
	local ba = game:GetButtonArray()
	if not pstfTbc.on and PSTF_MovesNow then PSTF_MovesNow() end
	local was, wasAt = pstfBarPopup()
	-- [tbc] bar_moves_only with the classic bottom bar: only the maneuvers; the engine's own bar has the
	-- weapon, spell, item and ability buttons, so the rows are not read at all
	local engineRows = not (pstfTbc.movesOnly and not pstfBg3)
	local rows = {}
	for r, row in ipairs(pstfBarRows) do rows[r] = {r, const and const[row[2]]} end
	-- lists another mod's bar buttons open (ExtraBarLists, ui_layout.h): with the abilities, what is there already left out
	for _, st in ipairs(pstfBarExtra or {}) do table.insert(rows, {4, st, true}) end
	local function listed(icon, tip)
		for _, b in ipairs(engineBar) do if b.row == 4 and b.icon == icon and b.tip == tip then return true end end
		return false
	end
	for _, row in ipairs(rows) do
		local r, st = row[1], engineRows and row[2]
		if st then
			if PSTF_BarUses then PSTF_BarUses(0) end
			ba:SetState(st)
			-- the engine shows 10 of a list longer than 12 at a time (scroll arrows in slots 0 and 11): every
			-- part of it, scrolled there (PSTF_BarScroll), each entry remembering its scroll index and slot
			local n = PSTF_BarCount and PSTF_BarCount() or 0
			local scrolls = {{nil, 0, 11}}
			if n > 12 and PSTF_BarScroll then
				scrolls = {}
				local idx = 0
				while idx < n do
					local first, last = PSTF_BarScroll(idx)
					if not first or first < 0 then break end
					table.insert(scrolls, {idx, first, math.min(last, first + n - idx - 1)})
					idx = idx + (last - first + 1)
				end
			end
			for _, sc in ipairs(scrolls) do
				if sc[1] then
					if PSTF_BarUses then PSTF_BarUses(0) end
					PSTF_BarScroll(sc[1])
				end
				local uses, i = {}, 0
				for n in string.gmatch(PSTF_BarUses and PSTF_BarUses(r) or '', '(%-?%d+);') do table.insert(uses, tonumber(n)) end
				for icon, on in string.gmatch(PSTF_BarSlots(), '([^:;]*):(%d);') do
					if icon ~= '' and i >= sc[2] and i <= sc[3] then
						local tip = actionBarTooltip and actionBarTooltip[i]
						-- never the engine's Guard button (weapons / abilities rows; a spell such as Protection from Evil is no Guard)
						if not ((r == 1 or r == 4) and isGuard(tip)) and not (row[3] and listed(icon, tip)) then
							local w, h = iconSize(icon)
							table.insert(engineBar, {row = r, state = st, slot = i, scroll = sc[1], icon = icon, on = on == '1', tip = tip, w = w, h = h, uses = uses[i + 1]})
						end
					end
					i = i + 1
				end
			end
			if scrolls[1] and scrolls[1][1] then PSTF_BarScroll(0) end
		end
	end
	if was and engineRows then ba:SetState(was) PSTF_BarScroll(wasAt) end
	if pstfMv.on then
		for _, m in ipairs(pstfMoves) do
			-- who cannot trip or block (not a warrior now, Morte for Block) does not get the button
			local hidden = (m.id == 'trip' and pstfMv.mayTrip == false) or (m.id == 'block' and pstfMv.mayBlock == false)
				or (m.id == 'turn' and not pstfMv.mayTurn)  -- Turn Undead: priests from the character maker only
			if not hidden then
				local icon = m.icon
				local w, h = iconSize(icon)
				table.insert(bar, {row = 0, move = true, id = m.id, m = m, icon = icon, on = true, tip = m.tip, w = w, h = h})
			end
		end
	end
	for _, id in ipairs(pstfMv.on and pstfMv.acts or {}) do
		local m = pstfActs[id]
		if m then
			local w, h = iconSize(m.icon)
			table.insert(bar, {row = 0, move = true, id = id, m = m, icon = m.icon, on = true, tip = m.tip, w = w, h = h})
		end
	end
	for _, e in ipairs(engineBar) do table.insert(bar, e) end
	-- a new owner (the next party member's turn) starts on the first page
	local owner = pstfTbc.on and pstfTbc.slot or -1
	if owner ~= pstfBarOwner then pstfBarPage = 1 pstfBarOwner = owner end
	pstfBar = bar
	pstfBarHot = Infinity_GetINIValue('Game Options', 'Hotkeys On Tooltips', 1) ~= 0
	pstfBarT = Infinity_GetClockTicks()
	pstfBarFor = PSTF_BarWho and PSTF_BarWho() or ''
end
)LUA";
// The hotbar's entry for each weapon action, from the table of weapon_actions.h.
std::string ActRowsLua() {
  std::string s = "pstfActs = {";
  for (const ActRule& r : kActs) {
    const auto text = [](T t) { return std::string("pstfTx('") + kTexts[static_cast<int>(t)].key + "')"; };
    s += std::string(r.id) + "=pstfAct('" + r.id + "','" + r.icon + "'," + text(r.name) + "," + text(r.desc) + "),";
  }
  return s + "}\n";
}
const char* kLuaBar1 = R"LUA(
-- Out of a fight (BG3 layout) the bar follows the selection: collected as somebody else is selected and once a second, never
-- while a spell, ability or item is being aimed (game state 0 = normal cursor) or off the world screen.
function pstfBarTick()
	if pstfTbc.on or not pstfBg3 then return false end
	local now = Infinity_GetClockTicks()
	local other = PSTF_BarWho and PSTF_BarWho() ~= pstfBarFor
	if (other or now - pstfBarT > 1000) and game:GetState() == 0 and e:GetActiveEngine() == e:GetEngineWorld() then
		pstfBarCollect()
	end
	return false
end
function pstfBarPerPage() return pstfBg3 and PSTF_BAR_COLS * PSTF_BAR_ROWS or PSTF_BAR end
function pstfBarPages() return math.max(1, math.ceil(#pstfBar / pstfBarPerPage())) end
function pstfBarShown() return (pstfTbc.on and pstfTbc.party) or (pstfBg3 and not pstfTbc.on) end
-- the engine's Talk button (kept by the BG3 layout, ui_layout.h) goes with the hotbar on a non-party turn
function pstfTalkShown() return not (pstfTbc.on and not pstfTbc.party) end
-- Combat mode button, the bar's top-left corner (BG3) / the turn strip's right end (classic): a bronze plaque that says the mode
-- fights are in now, "Turn-based combat" (gold) or "Real-time combat" (pale verdigris). The DLL sets pstfTurnBased every frame;
-- a click asks for the other mode (taken on the next world tick, with its sound).
pstfTurnBased = true
function pstfModeText()
	if pstfClockOn() then return timer:GetCurrentClockTime() end
	return pstfTurnBased and pstfTx('tbc.mode_turn') or pstfTx('tbc.mode_real')
end
function pstfModeColor()
	if pstfClockOn() then return 0xE8ECF0 end
	return pstfTurnBased and 0x78C4E8 or 0xC4D6AA
end
-- it sits where the attack die's box comes down, and the box's fill is see-through: gone while the box shows
function pstfModeShown() return pstfBarOpen and not (pstfDiceOn and pstfDiceOn()) end
function pstfModeTip()
	local k = PSTF_MODE_KEY ~= '' and (' (' .. PSTF_MODE_KEY .. ')') or ''
	if pstfTurnBased then return pstfTx('tbc.mode_tip_turn', k) end
	return pstfTx('tbc.mode_tip_real', k)
end
function pstfModeClick() PSTF_CombatMode(-1, 'the HUD button') end
function pstfBarEntry(k)
	if not pstfBarShown() or k > pstfBarPerPage() then return nil end
	local off = pstfBg3 and (pstfBarPage - 1) * pstfBarPerPage() or 0
	return pstfBar[k + off]
end
function pstfBarOn(k) return pstfBarEntry(k) ~= nil end
function pstfBarIcon(k) local e = pstfBarEntry(k) return e and e.icon or '' end
function pstfBarTip(k)
	local e = pstfBarEntry(k)
	if not e then return nil end
	if e.move and e.id == 'trip' and pstfMv.armed then return pstfTx('tbc.trip_armed') end
	if e.m and e.m.act then
		if pstfMv.act == e.id then return pstfTx('move.act_armed', e.tip) end
		return pstfBarKeyTip(k, pstfBarUses and pstfTx('move.act_left', e.tip, (pstfMv.left or {})[e.id] or 0) or e.tip)
	end
	if e.move and e.id == 'block' and (pstfMv.stacks or 0) > 0 then return pstfTx('tbc.blocking', pstfMv.stacks) end
	if e.move and e.id == 'turn' and pstfTbc.on and (pstfMv.undead or 0) == 0 then return pstfBarKeyTip(k, pstfTx('move.turn_none')) end
	return pstfBarKeyTip(k, e.tip)
end
-- [tbc] bar_uses: how often a button can still be used, in its corner: a weapon action's uses left, the times a spell is memorised,
-- a stack's size, an item's charges (bar_uses.h). Gold while a weapon action is ready for the next attack.
function pstfBarUse(k)
	local e = pstfBarUses and pstfBarEntry(k)
	if not e then return '' end
	if e.m then return e.m.act and tostring((pstfMv.left or {})[e.id] or 0) or '' end
	return (e.uses or -1) >= 0 and tostring(e.uses) or ''
end
function pstfBarUseOn(k) return pstfBarUse(k) ~= '' end
function pstfBarUseColor(k)
	local e = pstfBarEntry(k)
	if e.move and pstfMv.act == e.id then return 0x3CC8FF end
	return pstfBarUsable(k) and 0xE8F4FA or 0x8C9AA0
end
function pstfBarUsable(k)
	local e = pstfBarEntry(k)
	if e == nil or not e.on or (pstfTbc.on and pstfTbc.busy) then return false end
	if e.move then return pstfTbc.on and pstfMv[e.id] == true end
	if pstfTbc.on then return not pstfTbc.used end
	return true
end
function pstfBarClick(k)
	if pstfTbc.on and pstfTbc.busy then return end
	local e = pstfBarEntry(k)
	if not e or not e.on then return end
	if e.move then
		if pstfTbc.on and pstfMv[e.id] then PSTF_Maneuver(e.id) end
		return
	end
	local ba = game:GetButtonArray()
	ba:SetState(e.state)
	if e.scroll then PSTF_BarScroll(e.scroll) end
	ba:OnLButtonPressed(e.slot)
end
-- Right-click: the description, as the engine's own bar shows it (spell / item description), or ours (maneuvers).
function pstfBarRClick(k)
	if pstfTbc.on and pstfTbc.busy then return end -- the engine's bar is empty while nobody is selected
	local e = pstfBarEntry(k)
	if not e then return end
	if e.move then
		if e.m then pstfMoveDesc(e.m) end
		return
	end
	local ba = game:GetButtonArray()
	ba:SetState(e.state)
	if e.scroll then PSTF_BarScroll(e.scroll) end
	local shifted = PSTF_BarShift and PSTF_BarShift(e.slot, 1) == 1  -- the engine looks up the wrong entry for slot 11
	ba:OnRButtonPressed(e.slot)
	if shifted then PSTF_BarShift(e.slot, 0) end
end
function pstfBarPagesOn() return pstfBg3 and pstfBarShown() and pstfBarPages() > 1 end
function pstfBarCanPrev() return pstfBarPage > 1 end
function pstfBarCanNext() return pstfBarPage < pstfBarPages() end
function pstfBarPrev() if pstfBarPage > 1 then pstfBarPage = pstfBarPage - 1 end end
function pstfBarNext() if pstfBarPage < pstfBarPages() then pstfBarPage = pstfBarPage + 1 end end
function pstfBarPageTip() return pstfTx('tbc.page', pstfBarPage, pstfBarPages()) end
-- the icon keeps its own aspect inside its square (item icons are not square)
local function iconArea(k, e, x, y, size)
	local w, h = e and e.w or size, e and e.h or size
	local s = math.min(size / w, size / h)
	local fw, fh = math.max(1, math.floor(w * s + 0.5)), math.max(1, math.floor(h * s + 0.5))
	Infinity_SetArea('pstfBarBtn' .. k, x + math.floor((size - fw) / 2), y + math.floor((size - fh) / 2), fw, fh)
	Infinity_SetArea('pstfBarHit' .. k, x, y, size, size)
	-- the mouse on Turn Undead: its reach and whom it may turn are drawn (tbc::TurnUndeadAim)
	if e and e.move and e.id == 'turn' and PSTF_TurnHover then PSTF_TurnHover(x, y, size) end
	Infinity_SetArea('pstfBarTag' .. k, x, y, 5 + 6 * #pstfBarKeyTag(k), 13)  -- its dark backing is as wide as the key's name
	local uw = 7 + 6 * #pstfBarUse(k)
	Infinity_SetArea('pstfBarUse' .. k, x + size - uw, y + size - 14, uw, 14)
end
local function hide(name) Infinity_SetArea(name, -100, -100, 1, 1) end
function pstfBarLayout(sw, sh)
	local placed = {}
	local ql = pstfQuickLootRect(sw, sh)
	pstfQlNote(ql)
	pstfStFollow(sw, sh)
	if pstfBg3 then
		if pstfBarPage > pstfBarPages() then pstfBarPage = pstfBarPages() end
		-- where the portraits were in the bottom bar: a page of 2 rows x PSTF_BAR_COLS, the page arrows
		-- right of it, End Turn at the right end; the turn strip (action, attacks, movement) in the
		-- bar's left part where the weapon/spell/item/ability buttons were
		local x0, y0 = math.floor((sw - 1024) / 2), sh - 85
		local size, step = 38, 41
		for k = 1, math.min(pstfBarPerPage(), PSTF_BAR) do
			local e = pstfBarEntry(k)
			if e then
				local col, row = (k - 1) % PSTF_BAR_COLS, math.floor((k - 1) / PSTF_BAR_COLS)
				local x, y = x0 + 342 + col * 42, y0 + 3 + row * step
				Infinity_SetArea('pstfBarBg' .. k, x - 1, y - 1, size + 2, size + 2)
				iconArea(k, e, x, y, size)
				placed[k] = true
			end
		end
		local px = x0 + 342 + PSTF_BAR_COLS * 42
		area('pstfPageUp', px, y0 + 5, 22, 36)
		area('pstfPageDn', px, y0 + 44, 22, 36)
		area('pstfEndTurn', x0 + 788, y0 + 13, 60, 60)
		local sx, sy = x0 + 112, y0
		-- the mode plaque at the bar's top-left corner, left of the turn strip: the engine's formations bar is 752 px centred, so its
		-- left edge is x0 + 136 and the plaque (x0 + 2, 128 wide) stays 6 px clear of it at every screen width, and more of the
		-- narrower Quickloot bar (690 px) -- it never moves while they open and close. Hidden while the attack die's box shows (pstfModeShown)
		pstfModeAt = {x0 + 2, sy - 24, 128, 22}  -- (tests click its middle)
		area('pstfMode', x0 + 2, sy - 24, 128, 22)
		area('pstfModeText', x0 + 2, sy - 24, 128, 22)
		area('pstfPanel', sx - 2, sy + 3, 182, 79)
		area('pstfActOk', sx + 4, sy + 8, 20, 20)
		area('pstfActWait', sx + 4, sy + 8, 20, 20)
		area('pstfActNo', sx + 4, sy + 8, 20, 20)
		area('pstfActionText', sx + 28, sy + 6, 150, 24)
		area('pstfActionTextUsed', sx + 28, sy + 6, 150, 24)
		area('pstfAttacksText', sx + 6, sy + 30, 170, 22)
		area('pstfMoveBack', sx + 1, sy + 54, 176, 24)
		area('pstfMoveFill', sx + 4, sy + 56, 170, 20)
		area('pstfMoveGlass', sx + 1, sy + 54, 176, 24)
		area('pstfMoveText', sx + 4, sy + 56, 170, 20)
	else
		-- one row (BG3) above the turn strip, a wider gap between the groups; wraps past 18
		local n = math.min(#pstfBar, PSTF_BAR)
		local size, gap, sep = 40, 4, 14
		local perRow = 18
		local half = 256  -- the turn strip's
		local rows = math.max(1, math.ceil(n / perRow))
		-- the group (hotbar rows, turn strip, End Turn) lifts above an open Quickloot or formations bar and above the
		-- portraits' status icons; the mode plaque stays put at its own spot right of the bar (below) and never lifts
		local top = pstfClassicTop(sw, sh)
		local lift = top < sh - 85 and math.max(0, sh - 128 + 42 - top + 4) or 0
		local py = sh - 128 - lift
		for row = 0, rows - 1 do
			local first, last = row * perRow + 1, math.min(n, (row + 1) * perRow)
			local width = 0
			for k = first, last do
				width = width + size + gap
				if k > first and pstfBar[k].row ~= pstfBar[k - 1].row then width = width + sep end
			end
			half = math.max(half, math.ceil(width / 2))
			local x = math.floor(sw / 2 - (width - gap) / 2)
			local y = py - 8 - (rows - row) * (size + gap)
			for k = first, last do
				if k > first and pstfBar[k].row ~= pstfBar[k - 1].row then x = x + sep end
				Infinity_SetArea('pstfBarBg' .. k, x - 2, y - 2, size + 4, size + 4)
				iconArea(k, pstfBar[k], x, y, size)
				placed[k] = true
				x = x + size + gap
			end
		end
		hide('pstfPageUp') hide('pstfPageDn')
		pstfBarHalf = half
		pstfBarTopY = py - 8 - rows * (size + gap)  -- the attack die sits above the hotbar rows
		local stripX, stripY = math.floor(sw / 2) - 250, py
		area('pstfPanel', stripX - 6, stripY - 2, 512, 28)
		area('pstfActOk', stripX - 2, stripY + 2, 20, 20)
		area('pstfActWait', stripX - 2, stripY + 2, 20, 20)
		area('pstfActNo', stripX - 2, stripY + 2, 20, 20)
		area('pstfActionText', stripX + 22, stripY, 146, 24)
		area('pstfActionTextUsed', stripX + 22, stripY, 146, 24)
		area('pstfAttacksText', stripX + 170, stripY, 100, 24)
		area('pstfMoveBack', stripX + 273, stripY + 2, 206, 22)
		area('pstfMoveFill', stripX + 276, stripY + 4, 200, 18)
		area('pstfMoveGlass', stripX + 273, stripY + 2, 206, 22)
		area('pstfMoveText', stripX + 276, stripY + 4, 200, 18)
		area('pstfEndTurn', stripX + 508, stripY - 10, 52, 52)  -- under the hotbar's last row, however long it is
		-- the mode plaque right of the engine's formations bar (752 px centred: right edge floor((sw + 752) / 2)), 6 px
		-- clear of it and so of the narrower Quickloot bar, at its own spot (sh - 126): the group lifts above an open
		-- Quickloot bar, the plaque never moves. 150 wide, less where the screen ends first (128 at 1024).
		-- Hidden while the attack die's box shows (pstfModeShown)
		local mx = math.floor((sw + 752) / 2) + 6
		if pstfBarSlot then  -- the big party's bar reaches further on a wide screen: right of the last portrait's status icons
			local x, _, g = pstfBarSlot(pstfBarPlaces() - 1)
			mx = math.max(mx, math.floor((sw - 1024) / 2) + math.ceil(x + g) + 6)
		end
		local mw = math.min(150, sw - 2 - mx)
		pstfModeAt = {mx, sh - 126, mw, 22}
		area('pstfMode', mx, sh - 126, mw, 22)
		area('pstfModeText', mx, sh - 126, mw, 22)
	end
	for k = 1, PSTF_BAR do
		if not placed[k] then hide('pstfBarBtn' .. k) hide('pstfBarBg' .. k) hide('pstfBarHit' .. k) hide('pstfBarTag' .. k) hide('pstfBarUse' .. k) end
	end
	if PSTF_FreeView and pstfTbc.on then PSTF_FreeView(pstfFreeView(sw, sh)) end
end
-- PSTF_BAR's own frame hook: out of a fight nobody else lays the bar out.
function pstfBarMenuTick()
	pstfBarTick()
	if not pstfTbc.on then
		local sw, sh = Infinity_GetScreenSize()
		pstfBarLayout(sw, sh)
	end
	return false
end
)LUA";

// The Quickloot bar's place (its own literal: MSVC caps one at 16 KB).
const char* kLuaBar2 = R"LUA(
-- The gear (pause button) under the mouse: the engine shows the time right above it, which is where the BG3 layout's mode
-- plaque sits, so the plaque says the time meanwhile.
function pstfClockOn() return pstfBg3 and forceClockTooltip == true and timer ~= nil end
-- The engine has one button array for its own popup (WORLD_CONTEXT_BAR) and for our rows: the state and scroll the open
-- popup shows, to be put back after reading the rows. nil = no popup open.
function pstfBarPopup()
	if not PSTF_BarState or not Infinity_IsMenuOnStack('WORLD_CONTEXT_BAR') then return nil end
	return PSTF_BarState()
end
-- Keys: F1..F12 press the first twelve buttons of the page on screen, Ctrl+F1..F8 the rest; with Shift the description, as on
-- the engine's bar. A key the player bound to something else (keymap, mode_key, end_turn_key) stays theirs.
pstfBarHot = true
local function barKey(k)  -- F key number, with Ctrl
	if k > 12 then return k - 12, true end
	return k, false
end
local function keyFree(k)
	local f, ctrl = barKey(k)
	return k <= 24 and PSTF_BarKeyFree ~= nil and PSTF_BarKeyFree(f, ctrl and 1 or 0) == 1
end
-- The engine names the key by the slot in its own row ("F1 : Clot Charm"), so each of our rows began with F1 again.
function pstfBarKeyTip(k, tip)
	if type(tip) ~= 'string' then return tip end
	local own, rest = string.match(tip, '^F(%d+) : (.*)$')
	if own and tonumber(own) <= 12 and keyFree(tonumber(own)) then tip = rest end
	if not pstfBarHot or not keyFree(k) then return tip end
	local f, ctrl = barKey(k)
	return (ctrl and pstfTx('key.ctrl', 'F' .. f) or 'F' .. f) .. ' : ' .. tip
end
function pstfBarMods() return PSTF_KeyMods() end  -- alt, ctrl, shift held (0/1)
local function barKeySlot(f)
	local alt, ctrl, shift = pstfBarMods()
	return f + (ctrl == 1 and 12 or 0), alt == 1, shift == 1
end
local function keysOurs()
	if not pstfBarOpen or not PSTF_KeyMods or e:GetActiveEngine() ~= e:GetEngineWorld() then return false end
	-- the engine's popup and formations bar take these keys themselves
	return not (Infinity_IsMenuOnStack('WORLD_CONTEXT_BAR') or Infinity_IsMenuOnStack('WORLD_FORMATION'))
end
-- [tbc] bar_keys: the key in the button's top-left corner ("F1", "C-F1" = Ctrl+F1), only while pressing it reaches the button
function pstfBarKeyTagOn(k) return pstfBarKeyTags and pstfBarOn(k) and keysOurs() and keyFree(k) end
function pstfBarKeyTag(k)
	local f, ctrl = barKey(k)
	return ctrl and pstfTx('key.ctrl_short', 'F' .. f) or 'F' .. f
end
function pstfBarKeyTagColor(k) return pstfBarUsable(k) and 0xE8F4FA or 0x8C9AA0 end
function pstfBarKeyOn(f)
	if not keysOurs() then return false end
	local k, alt = barKeySlot(f)
	return not alt and pstfBarOn(k) and keyFree(k)
end
function pstfBarKey(f)
	local k, _, shift = barKeySlot(f)
	local it = pstfBarEntry(k)
	if not it then return end
	if PSTF_Note then PSTF_Note('hud: hotbar button ' .. k .. ' by key: ' .. tostring(pstfBarTip(k)) .. (pstfBarUsable(k) and '' or ' (not usable now)')) end
	if shift then pstfBarRClick(k) else pstfBarClick(k) end
end
-- The engine's Quickloot bar (WORLD_QUICKLOOT): 690x66, centred, right above the bottom bar (its onOpen offsets it by
-- -toolbarTop). nil while it is closed. Both mode plaques sit beside it without moving: BG3 at the bar's left
-- corner, classic right of its right edge; the classic group lifts above it while it is open, the plaque stays
-- put beside it.
function pstfQuickLootRect(sw, sh)
	if not Infinity_IsMenuOnStack('WORLD_QUICKLOOT') then return nil end
	return {math.floor((sw - 690) / 2), sh - (toolbarTop or 85) - 66, 690, 66}
end
-- The engine's formations bar (WORLD_FORMATION): 752x66 at the same place, so the wider of the two counts.
function pstfFormationRect(sw, sh)
	if not Infinity_IsMenuOnStack('WORLD_FORMATION') then return nil end
	return {math.floor((sw - 752) / 2), sh - (toolbarTop or 85) - 66, 752, 66}
end
-- What the fight HUD leaves of the screen: left, top, right, bottom ([tbc] camera_action keeps both ends of an attack in it).
-- Left: the portrait column with its status icons (BG3). Top: the turn order cards and the title under them. Bottom: the
-- bars and the mode plaque (BG3), the hotbar rows (classic).
function pstfFreeView(sw, sh)
	local left, top = 0, (pstfStripBottom or 0) + (pstfTitle() ~= '' and 28 or 0)
	local open = pstfOpenBar(sw, sh)
	local bottom = math.min(open and open[2] or sh, sh - 109)
	if pstfBg3 then
		local _, _, g = pstfPortRect(0)
		local icons = 0
		for _, s in pairs(pstfStat) do icons = math.max(icons, math.min(4, #s)) end
		left = 4 + g + (icons > 0 and 4 + icons * (PSTF_ST_PX + 3) or 0)
	else
		bottom = math.min(bottom, pstfBarTopY or bottom)
	end
	local d = pstfDiceAt or {}
	return left, top, sw, bottom, d[1] or 0, d[2] or 0, d[3] or 0, d[4] or 0, pstfHudRects(sw, sh, left)
end
-- The HUD's pieces themselves, x, y, w, h each (12 at most): a creature beside one is in plain sight and moves no camera.
function pstfHudRects(sw, sh, left)
	local t = {}
	local function add(x, y, w, h) t[#t + 1] = x t[#t + 1] = y t[#t + 1] = w t[#t + 1] = h end
	local mid, foot = math.floor(sw / 2), sh - 85
	local s = pstfStripAt
	if s and pstfStripBottom then add(s[1], 0, s[2] - s[1], pstfStripBottom) end
	if pstfTitle() ~= '' then add(mid - 150, (pstfStripBottom or 0) + 6, 300, 22) end
	local o = pstfOpenBar(sw, sh)
	if o then add(o[1], o[2], o[3], o[4]) end
	if pstfModeAt then add(pstfModeAt[1], pstfModeAt[2], pstfModeAt[3], pstfModeAt[4]) end
	local n = Infinity_GetNumCharacters()
	if pstfBg3 then
		add(mid - 512, foot, 1024, 85)
		local x, y, g = pstfPortRect(0)
		add(x, y, left - x, n * g)
	else
		add(0, foot, sw, 85)
		if pstfBarTopY then add(mid - pstfBarHalf, pstfBarTopY, math.max(pstfBarHalf, 310) + pstfBarHalf, foot - pstfBarTopY) end
		local top = pstfClassicTop(sw, sh)
		if top < foot and n > 0 then
			local x, last, g = pstfPortOrigin(0), pstfPortOrigin(n - 1)
			_, _, g = pstfPortOrigin(n - 1)
			add(x, top, last + g - x, foot - top)
		end
	end
	return (table.unpack or unpack)(t)
end
function pstfOpenBar(sw, sh) return pstfFormationRect(sw, sh) or pstfQuickLootRect(sw, sh) end
-- Classic layout: the status icons stand above their portrait, as many side by side as its place is wide (two), above an
-- open Quickloot or formations bar too. pstfStBase = the y they stand on, pstfClassicTop = the y of the highest one's top.
function pstfStPer(g) return math.max(1, math.min(4, math.floor((g + 3) / (PSTF_ST_PX + 3)))) end
function pstfStBase(sw, sh)
	local o = pstfOpenBar(sw, sh)
	return o and o[2] or sh - 85
end
function pstfStRows()
	local rows = 0
	for p, s in pairs(pstfStat) do
		local _, _, g = pstfPortOrigin(p)
		rows = math.max(rows, math.ceil(math.min(#s, PSTF_ST_ICONS) / pstfStPer(g)))
	end
	return rows
end
function pstfClassicTop(sw, sh)
	local rows = pstfStRows()
	return pstfStBase(sw, sh) - (rows > 0 and rows * (PSTF_ST_PX + 3) + 2 or 0)
end
-- the icons follow a bar that opens and a party that grows (the DLL lays them out only when they change)
function pstfStFollow(sw, sh)
	local key = sw .. ' ' .. sh .. ' ' .. (pstfBg3 and 0 or pstfStBase(sw, sh)) .. ' ' .. Infinity_GetNumCharacters()
	if key == pstfStKey then return end
	pstfStKey = key
	pstfStatusLayout()
end
function pstfQlNote(ql)
	if (ql ~= nil) == (pstfQlWas == true) then return end
	pstfQlWas = ql ~= nil
	if PSTF_Note then
		if pstfBg3 then
			PSTF_Note(ql and ('hud: Quickloot bar open at y ' .. ql[2] .. ': the mode button sits left of it, in place') or 'hud: Quickloot bar closed: the mode button is still in place')
		else
			PSTF_Note(ql and ('hud: Quickloot bar open at y ' .. ql[2] .. ': the bar group lifts above it, the mode button sits right of it, in place') or 'hud: Quickloot bar closed: the mode button is still in place')
		end
	end
end
)LUA";

const char* kLuaStatus = R"LUA(
-- Status icons (buffs red-framed debuffs gold-framed... as in the GemRB fork): next to each party
-- portrait and on the hover card. The DLL fills pstfStat[slot] / pstfHov.icons with
-- {b = bam, n = name strref (t = the name itself when there is none), r = rounds left, d = debuff, fit = {x,y,w,h}, f = {x,y,w,h, ...}} where fit is
-- the icon inside its box and f the drained frame (offsets in the box), then calls pstfStatusLayout().
pstfStat = {}
pstfHov = {on = false, icons = {}}
function pstfSt(p, i)
	if p < 0 then return pstfHovOn() and pstfHov.icons and pstfHov.icons[i] or nil end
	if p >= 100 then  -- under turn order card p - 100
		local c = pstfCardOn(p - 100) and pstfTbc.cards[p - 100] or nil
		return c and c.st and c.st[i] or nil
	end
	local s = pstfStat[p]
	return s and s[i] or nil
end
function pstfStOn(p, i) return pstfSt(p, i) ~= nil end
function pstfStIcon(p, i) local s = pstfSt(p, i) return s and s.b or '' end
function pstfStTip(p, i)
	local s = pstfSt(p, i)
	if not s then return nil end
	local name = (s.n and s.n >= 0) and Infinity_FetchString(s.n) or s.t or s.b
	local kind = s.d and pstfTx('st.debuff') or pstfTx('st.buff')
	if s.r == 0 then return name .. '\n' .. pstfTx('st.until_end', kind) end  -- Armor: no countdown
	return name .. '\n' .. pstfTx(s.r == 1 and 'st.round_left' or 'st.rounds_left', kind, s.r)
end
function pstfStSeg(p, i, k, debuff)
	local s = pstfSt(p, i)
	return s ~= nil and (s.d and true or false) == debuff and s.f and s.f[4 * k] ~= nil
end
local function stName(p, i) return 'pstfSt' .. (p < 0 and 'H' or tostring(p)) .. '_' .. i end
local function placeIcon(p, i, x, y, size)
	local s = pstfSt(p, i)
	local n = stName(p, i)
	if not s then
		Infinity_SetArea(n .. 'O', -100, -100, 1, 1)
		return
	end
	Infinity_SetArea(n .. 'O', x, y, size, size)
	Infinity_SetArea(n .. 'B', x + 2, y + 2, size - 4, size - 4)
	local f = s.fit or {0, 0, size, size}
	Infinity_SetArea(n .. 'I', x + f[1], y + f[2], f[3], f[4])
	for k = 1, 5 do
		local q = s.f and s.f[4 * k] and k or nil
		if q then
			local a, b, c, d = s.f[4 * k - 3], s.f[4 * k - 2], s.f[4 * k - 1], s.f[4 * k]
			Infinity_SetArea(n .. 'G' .. k, x + a, y + b, c, d)
			Infinity_SetArea(n .. 'R' .. k, x + a, y + b, c, d)
		end
	end
end
pstfPlaceIcon = placeIcon  -- the turn order's statuses (pstfTbcLayout, another chunk)
-- where the portrait of party slot p sits: BG3 column (pstfPortRect) or the engine bar
function pstfPortOrigin(p)
	if pstfBg3 and pstfPortRect then return pstfPortRect(p) end
	local sw, sh = Infinity_GetScreenSize()
	local x0 = math.floor((sw - 1024) / 2)
	if pstfBarSlot then  -- the bar with room for more (ui_layout.h ClassicBarBig)
		local x, y, g = pstfBarSlot(p)
		return x0 + x, sh - 85 + y, g
	end
	return x0 + 338 + p * 85, sh - 85, 85
end
function pstfStatusLayout()
	local size, gap = PSTF_ST_PX, 3
	local sw, sh = Infinity_GetScreenSize()
	local base = pstfStBase(sw, sh)
	for p = 0, PSTF_ST_SLOTS - 1 do
		local x, y, g = pstfPortOrigin(p)
		local per = pstfBg3 and 4 or pstfStPer(g)
		local rows = math.ceil(math.min(#(pstfStat[p] or {}), PSTF_ST_ICONS) / per)
		local left = x + math.floor((g - per * (size + gap) + gap) / 2)
		for i = 1, PSTF_ST_ICONS do
			local col, row = (i - 1) % per, math.floor((i - 1) / per)
			local ix, iy
			if pstfBg3 then
				ix, iy = x + g + 4 + col * (size + gap), y + 4 + row * (size + gap)
			else
				-- above the engine bar's portrait
				ix, iy = left + col * (size + gap), base - 2 + (row - rows) * (size + gap)
			end
			placeIcon(p, i, ix, iy, size)
		end
	end
	pstfHovLayout(sw, sh)
end
-- the card itself (name, health bar, statuses) may be hidden by [tbc] hover_card while the hit chance by the cursor stays
function pstfHovOn() return pstfHov.on and pstfHov.card end
function pstfHovName()
	if (pstfHov.name or -1) >= 0 then return Infinity_FetchString(pstfHov.name) end
	return pstfHov.str or ''
end
function pstfHovLvOn() return pstfHovOn() and (pstfHov.lv or 0) > 0 end
function pstfHovLv() return pstfTx('tbc.level', pstfHov.lv or 0) end
function pstfHovSubOn() return pstfHovOn() and (pstfHov.sub or '') ~= '' end
function pstfHovHpOn() return pstfHovOn() and (pstfHov.max or 0) > 0 end
function pstfHovHp() return tostring(pstfHov.hp or 0) .. '/' .. tostring(pstfHov.max or 0) end
-- BG3: the hit chance sits next to the attack cursor, not on the card
function pstfHovHitOn()
	return pstfHov.on and pstfHov.foe and pstfHov.aim and (pstfHov.chance or -1) >= 0 and (pstfHov.cx or -1) >= 0
end
function pstfHovHit() return string.format('%d%%', pstfHov.chance) end
-- UI px from the cursor's hot spot to just past the attack cursor's right edge (CURSORS / CURS2X cycle 12: 44 / 110
-- screen px wide, hot spot at its left edge), so the chance is never under the axe
function pstfCursorClear()
	local sw = Infinity_GetScreenSize()
	local pw = (pstfHov.pw or 0) > 0 and pstfHov.pw or sw
	local dbl = tonumber(Infinity_GetINIValue('Graphics', 'Use Double Size Cursors', 0)) == 1
	return math.floor((dbl and 110 or 44) * sw / pw + 0.5) + 4
end
function pstfHovIconName(i)
	local s = pstfSt(-1, i)
	if not s then return '' end
	return (s.n and s.n >= 0) and Infinity_FetchString(s.n) or s.t or ''
end
-- a text's width at a point size (cached). Infinity_GetContentHeight only grows when a line breaks, and a line
-- breaks between words only: the narrowest one-line width of the text plus ' |' is its width + space + bar; the space and
-- bar come from '| |' and '|| |' (bar = their difference).
pstfTextWidths = {}
local function oneLine(font, t, pt)
	local one = Infinity_GetContentHeight(font, 4000, t, pt, 0)
	local lo, hi = 1, 2400
	while hi - lo > 1 do
		local mid = math.floor((lo + hi) / 2)
		if Infinity_GetContentHeight(font, mid, t, pt, 0) > one then lo = mid else hi = mid end
	end
	return hi
end
function pstfTextWidth(t, pt, font)
	font = font or 'VOLLKORN'
	local key = font .. pt .. '|' .. t
	local w = pstfTextWidths[key]
	if w then return w end
	if t == '' then return 0 end
	local ck = font .. pt .. '|#cal'
	local cal = pstfTextWidths[ck]
	if not cal then
		local two, three = oneLine(font, '| |', pt), oneLine(font, '|| |', pt)
		local bar = three - two
		cal = {bar = bar, space = two - 2 * bar}
		pstfTextWidths[ck] = cal
	end
	w = math.max(1, oneLine(font, t .. ' |', pt) - cal.space - cal.bar)
	pstfTextWidths[key] = w
	return w
end
-- hover card, BG3: top centre (under the initiative row in a fight), no panel: the name with "Lv. N" after it,
-- the class or stance under it, a long red health bar with bronze ends and "hp/max" in it, then the statuses as
-- icon + name in one row.
function pstfHovLayout(sw, sh)
	if not pstfHov.on then return end
	local cx = math.floor(sw / 2)
	-- under the turn order's statuses and the Round title, if it shows
	local y = pstfHov.fight and ((pstfStripBottom or 117) + (pstfRoundTitle and 30 or 6)) or 10
	local name = pstfHovName()
	local nw = pstfTextWidth(name, 22)
	local lw = pstfHovLvOn() and pstfTextWidth(pstfHovLv(), 14) or 0
	local nx = cx - math.floor((nw + (lw > 0 and lw + 6 or 0)) / 2)
	area('pstfHoverName', nx, y, nw + 8, 30)
	area('pstfHoverLv', nx + nw + 6, y + 6, lw + 8, 22)
	y = y + 28
	if pstfHovSubOn() then
		area('pstfHoverSub', cx - 200, y, 400, 20)
		y = y + 21
	end
	if pstfHovHpOn() then
		-- PFHPBAR: the track in its iron frame with bronze spear-point ends (30 px each side, 4 px above and
		-- below), the fill frame for the share, then the glass; 1:1 with the BAMs (340 x 14 bar)
		local bw, bh = 340, 14
		local bx = cx - bw / 2
		y = y + 5
		area('pstfHoverTrack', bx - 30, y - 4, bw + 60, bh + 8)
		area('pstfHoverFill', bx, y, bw, bh)
		area('pstfHoverGlass', bx - 30, y - 4, bw + 60, bh + 8)
		area('pstfHoverHp', bx, y - 3, bw, bh + 6)
		y = y + bh + 9
	end
	if pstfHovHitOn() then area('pstfHoverHit', pstfHov.cx + pstfCursorClear(), pstfHov.cy - 13, 80, 26) end
	local n = #(pstfHov.icons or {})
	if n > PSTF_HOV_ICONS then n = PSTF_HOV_ICONS end
	if n > 0 then
		local size, gap, tgap = PSTF_HOV_PX, 18, 6
		-- rows of icon + name, centred; a row breaks past 640 px
		local rows, row, rw = {}, {}, 0
		for i = 1, n do
			local w = size + tgap + pstfTextWidth(pstfHovIconName(i), 14)
			if #row > 0 and rw + gap + w > 640 then
				table.insert(rows, {items = row, w = rw})
				row, rw = {}, 0
			end
			table.insert(row, {i = i, w = w})
			rw = rw + (#row > 1 and gap or 0) + w
		end
		table.insert(rows, {items = row, w = rw})
		for _, r in ipairs(rows) do
			local x = cx - math.floor(r.w / 2)
			for _, it in ipairs(r.items) do
				placeIcon(-1, it.i, x, y, size)
				area('pstfHovIN' .. it.i, x + size + tgap, y, it.w - size - tgap + 8, size)
				x = x + it.w + gap
			end
			y = y + size + 4
		end
		for i = n + 1, PSTF_HOV_ICONS do placeIcon(-1, i, -100, -100, size) hide('pstfHovIN' .. i) end
	end
end
)LUA";

// Text and pictures over the world that are only there to be read: the mouse goes through them, so whoever stands
// under the health bar or a damage number can be picked (engine/ui_point.h asks with pstfThru set).
std::string Thru(const std::string& enabled) { return "not pstfThru and (" + enabled + ")"; }

std::string Label(const std::string& name, const std::string& enabled, const std::string& body) {
  return "\tlabel\n\t{\n\t\tname \"" + name + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" + enabled +
         "\"\n\t\tignoreEvents\n" + body + "\t}\n";
}

// One status icon: outline, dark box, the spell/item icon (tooltip: name, buff/debuff, rounds left), the
// drained frame in gold (buff) or red (debuff).
std::string StatusIconItems(const std::string& p, int i) {
  const std::string n = "pstfSt" + (p == "-1" ? std::string("H") : p) + "_" + std::to_string(i);
  const std::string args = p + ", " + std::to_string(i);
  const bool hover = p == "-1";  // the hover card's: names next to them, no tooltip, the mouse goes through
  const auto on = [&](const std::string& e) { return hover ? Thru(e) : e; };
  std::string m;
  m += Label(n + "O", on("pstfStOn(" + args + ")"), "\t\tfill 70 56 34 255\n");
  m += Label(n + "B", on("pstfStOn(" + args + ")"), "\t\tfill 14 11 8 240\n");
  m += "\tbutton\n\t{\n\t\tname \"" + n + "I\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" + on("pstfStOn(" + args + ")") +
       "\"\n\t\tbam lua \"pstfStIcon(" + args + ")\"\n" +
       (hover ? std::string("\t\tignoreEvents\n") : "\t\ttooltip lua \"pstfStTip(" + args + ")\"\n") + "\t}\n";
  for (int k = 1; k <= 5; ++k) {
    const std::string ks = std::to_string(k);
    m += Label(n + "G" + ks, on("pstfStSeg(" + args + ", " + ks + ", false)"), "\t\tfill 232 192 96 255\n");
    m += Label(n + "R" + ks, on("pstfStSeg(" + args + ", " + ks + ", true)"), "\t\tfill 226 84 60 255\n");
  }
  return m;
}

}  // namespace

StatusIconView MakeIconView(const StatusIcon& s, const std::string& bam, int32_t name_ref, int bam_w, int bam_h, int box) {
  StatusIconView v;
  v.parent = s.parent;
  v.bam = bam;
  v.name_ref = name_ref;
  v.rounds = s.rounds;
  v.debuff = s.debuff;
  const int inner = box - 2 * kStatusFramePx - 2;
  v.fit = FitIcon(bam_w, bam_h, inner);
  v.fit.x += kStatusFramePx + 1;
  v.fit.y += kStatusFramePx + 1;
  v.frame = DrainFrame(0, 0, box, kStatusFramePx, s.share);
  return v;
}

// The saving-throw banners (save_banner.h): one small menu per banner, so each fades on its own (menu opacity).
// PSTF_SaveBanner(i) is read once per drawn frame (pstfSvTick, the first item), the rest use that copy.
std::string BuildSaveBannerMenu() {
  std::string m = "`\nPSTF_SAVES = " + std::to_string(kSaveBanners) + R"LUA(
pstfSv = {}
for i = 1, PSTF_SAVES do pstfSv[i] = {on = false, f = 0, a = 0, good = false, t = ''} end
-- the text's width: the narrowest area that keeps it on one line (Infinity_GetContentHeight), cached per text
pstfSvWidths = {}
function pstfSvWidth(t)
	local w = pstfSvWidths[t]
	if w then return w end
	local one = Infinity_GetContentHeight('VOLLKORN', 4000, t, 18, 0)
	local lo, hi = 8, 1200
	while hi - lo > 2 do
		local mid = math.floor((lo + hi) / 2)
		if Infinity_GetContentHeight('VOLLKORN', mid, t, 18, 0) > one then lo = mid else hi = mid end
	end
	pstfSvWidths[t] = hi
	return hi
end
-- the whole banner (48 px icon, 8 px gap, text) centred over the head
function pstfSvTick(i)
	local s = pstfSv[i]
	local on, x, y, f, a, good, t = PSTF_SaveBanner(i)
	s.on = on == 1
	if not s.on then s.a = 0 return false end
	s.f, s.a, s.good, s.t = f, a, good == 1, t
	local tw = pstfSvWidth(t)
	local x0 = x - math.floor((48 + 8 + tw) / 2)
	Infinity_SetArea('pstfSvIcon' .. i, x0, y - 24, 48, 48)
	Infinity_SetArea('pstfSvText' .. i, x0 + 56, y - 16, tw + 8, 32)
	return false
end
function pstfSvAlpha(i) return pstfSv[i].a end
function pstfSvBam(i) return pstfSv[i].good and 'PFSVOK' or 'PFSVBAD' end
function pstfSvGuard(world)
	local pushed = false
	for i = 1, PSTF_SAVES do
		local want = world and PSTF_SaveBanner ~= nil and PSTF_SaveBanner(i) == 1
		if pstfMenuSync('PSTF_SAVE' .. i, want) then pushed = true end
	end
	return pushed
end
)LUA" + "`\n";
  for (int i = 1; i <= kSaveBanners; ++i) {
    const std::string n = std::to_string(i), on = Thru("pstfSv[" + n + "].on");
    m += "menu\n{\n\tname 'PSTF_SAVE" + n + "'\n\talign left top\n\tignoreEsc\n\tignoreFocus 1\n\topacity lua \"pstfSvAlpha(" + n +
         ")\"\n";
    m += "\tlabel\n\t{\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfSvTick(" + n + ")\"\n\t}\n";
    m += "\tbutton\n\t{\n\t\tname \"pstfSvIcon" + n + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" + on + "\"\n\t\tbam lua \"pstfSvBam(" + n +
         ")\"\n\t\tframe lua \"pstfSv[" + n + "].f\"\n\t\tignoreEvents\n\t}\n";
    // bone white, the engine's text shadow (as the video's dark drop shadow)
    m += "\tlabel\n\t{\n\t\tname \"pstfSvText" + n + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" + on + "\"\n\t\ttext lua \"pstfSv[" + n +
         "].t\"\n\t\ttext style \"normal\"\n\t\ttext font \"VOLLKORN\"\n\t\ttext point 18\n\t\ttext shadow 1\n"
         "\t\ttext color lua \"0xC8DEE8\"\n\t\talign left center\n\t\tignoreEvents\n\t}\n";
    m += "}\n";
  }
  return m;
}

// The initiative throw (init_dice.h): one menu over the world, read once per drawn frame (pstfIniTick, the first
// item). The full-screen item draws every die (PSTF_InitDraw), the banner "Roll for initiative!" goes over them,
// "Initiative N" under each die once it lies still. Everything lets the mouse through.
std::string BuildInitDiceMenu() {
  std::string m = "`\nPSTF_INIT_N = " + std::to_string(kInitDiceMax) + R"LUA(
pstfIni = {on = false, a = 0, ba = 0, bs = 1, mo = 0, l = {}}
for i = 1, PSTF_INIT_N do pstfIni.l[i] = {on = false, t = ''} end
pstfIniText = pstfTx('tbc.roll_initiative')
local function iniHide(n) Infinity_SetArea(n, -100, -100, 1, 1) end
local iniBanner = {'pstfIniRim', 'pstfIniBg', 'pstfIniLn1', 'pstfIniLn2', 'pstfIniBoxRim', 'pstfIniBox', 'pstfIniIcon', 'pstfIniTitle'}
function pstfIniTick()
	local sw, sh = Infinity_GetScreenSize()
	local on, a, ba, bs = PSTF_InitTick(sw, sh)
	pstfIni.on = on == 1
	if not pstfIni.on then pstfIni.a = 0 pstfIni.mo = 0 return false end
	pstfIni.a, pstfIni.ba, pstfIni.bs = a, ba, bs
	pstfIni.mo = ba > 0 and ba or a
	Infinity_SetArea('pstfIniDice', 0, 0, sw, sh)
	if ba > 0 then
		-- as the clip's: a dark plate with a gold rim and an inner gold line, the die in a gold-framed box at its left,
		-- gold capitals; it pops from 115 %
		local tw = pstfTextWidth and pstfTextWidth(pstfIniText, 30) or 330
		local h = math.floor(76 * bs)
		local box = h - math.floor(16 * bs)
		local w = math.floor((tw + 60) * bs) + box + 24
		local x, y = math.floor(sw / 2 - w / 2), math.floor(sh * 0.24 - h / 2)
		Infinity_SetArea('pstfIniRim', x - 2, y - 2, w + 4, h + 4)
		Infinity_SetArea('pstfIniBg', x, y, w, h)
		Infinity_SetArea('pstfIniLn1', x + 5, y + 5, w - 10, 1)
		Infinity_SetArea('pstfIniLn2', x + 5, y + h - 6, w - 10, 1)
		local bx, by = x + math.floor(8 * bs), y + math.floor(8 * bs)
		Infinity_SetArea('pstfIniBoxRim', bx - 2, by - 2, box + 4, box + 4)
		Infinity_SetArea('pstfIniBox', bx, by, box, box)
		local ir = math.floor(box * 0.40)
		pstfIni.icx, pstfIni.icy, pstfIni.ir = bx + math.floor(box / 2), by + math.floor(box / 2), ir
		Infinity_SetArea('pstfIniIcon', bx, by, box, box)
		Infinity_SetArea('pstfIniTitle', bx + box + math.floor(22 * bs), y, tw + 16, h)
	else
		for _, n in ipairs(iniBanner) do iniHide(n) end
		pstfIni.ir = nil
	end
	for i = 1, PSTF_INIT_N do
		local l = pstfIni.l[i]
		local lon, lx, ly, lt = PSTF_InitLabel(i)
		l.on = lon == 1
		if l.on then
			l.t = lt
			local tw = pstfTextWidth and pstfTextWidth(lt, 15) or 90
			Infinity_SetArea('pstfIniL' .. i, math.floor(lx - tw / 2 - 6), math.floor(ly - 11), math.floor(tw + 12), 22)
		else
			iniHide('pstfIniL' .. i)
		end
	end
	return false
end
function pstfIniAlpha() return pstfIni.mo end
-- the dice and the banner's die: drawn by GL from the item's frame (PFD20 frame 174 is blank)
function pstfIniDraw()
	if PSTF_InitDraw and pstfIni.on then
		local sw, sh = Infinity_GetScreenSize()
		PSTF_InitDraw(sw, sh)
	end
	return 174
end
function pstfIniIconDraw()
	if PSTF_InitIcon and pstfIni.ir then
		local sw, sh = Infinity_GetScreenSize()
		PSTF_InitIcon(pstfIni.icx, pstfIni.icy, pstfIni.ir, sw, sh)
	end
	return 174
end
function pstfIniGuard(world)
	local want = world and PSTF_InitOn ~= nil and PSTF_InitOn() == 1
	return pstfMenuSync('PSTF_INIT', want)
end
)LUA" + "`\n";
  m += "menu\n{\n\tname 'PSTF_INIT'\n\talign left top\n\tignoreEsc\n\tignoreFocus 1\n\topacity lua \"pstfIniAlpha()\"\n";
  m += "\tlabel\n\t{\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfIniTick()\"\n\t}\n";
  m += "\tbutton\n\t{\n\t\tname \"pstfIniDice\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" + Thru("pstfIni.on") +
       "\"\n\t\tbam \"PFD20\"\n\t\tframe lua \"pstfIniDraw()\"\n\t\tignoreEvents\n\t}\n";
  const std::string bon = Thru("pstfIni.on and pstfIni.ba > 0");
  m += Label("pstfIniRim", bon, "\t\tfill 196 156 74 255\n");
  m += Label("pstfIniBg", bon, "\t\tfill 22 18 16 238\n");
  m += Label("pstfIniLn1", bon, "\t\tfill 196 156 74 150\n");
  m += Label("pstfIniLn2", bon, "\t\tfill 196 156 74 150\n");
  m += Label("pstfIniBoxRim", bon, "\t\tfill 196 156 74 255\n");
  m += Label("pstfIniBox", bon, "\t\tfill 12 10 9 245\n");
  m += "\tbutton\n\t{\n\t\tname \"pstfIniIcon\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" + bon +
       "\"\n\t\tbam \"PFD20\"\n\t\tframe lua \"pstfIniIconDraw()\"\n\t\tignoreEvents\n\t}\n";
  m += Label("pstfIniTitle", bon,
             "\t\ttext lua \"pstfIniText\"\n\t\ttext style \"normal\"\n\t\ttext font \"VOLLKORN\"\n\t\ttext point 30\n"
             "\t\ttext shadow 1\n\t\ttext color lua \"0x5CC4EC\"\n\t\talign left center\n");
  for (int i = 1; i <= kInitDiceMax; ++i) {
    const std::string n = std::to_string(i);
    m += Label("pstfIniL" + n, Thru("pstfIni.on and pstfIni.l[" + n + "].on"),
               "\t\ttext lua \"pstfIni.l[" + n + "].t\"\n\t\ttext style \"normal\"\n\t\ttext font \"VOLLKORN\"\n"
               "\t\ttext point 15\n\t\ttext shadow 1\n\t\ttext color lua \"0xC8DEE8\"\n\t\talign center center\n");
  }
  m += "}\n";
  return m;
}

// The combat text lines (combat_text.h): one small menu per line, so each fades on its own (menu opacity).
// PSTF_CombatText(i) is read once per drawn frame (pstfCtTick, the first item); the labels use that copy.
std::string BuildCombatTextMenu() {
  std::string m = "`\nPSTF_CTN = " + std::to_string(kCtLines) + "\nPSTF_CT_NUMFONT = '" + kCtNumFont + "'" + R"LUA(
pstfCt = {}
for i = 1, PSTF_CTN do pstfCt[i] = {on = false, a = 0, n = 0, num = false, s = 0, k = 0, t = {'', '', '', ''}, c = {0, 0, 0, 0}} end
pstfCtStrs = {}
function pstfCtStr(t)
	if string.sub(t, 1, 1) ~= '@' then return t end
	local v = pstfCtStrs[t]
	if not v then
		v = Infinity_FetchString(tonumber(string.sub(t, 2)) or -1) or ''
		pstfCtStrs[t] = v
	end
	return v
end
function pstfCtWidth(t, pt, font)
	if pstfTextWidth then return pstfTextWidth(t, pt, font) end
	return string.len(t) * pt / 2
end
local function ctHide(n) Infinity_SetArea(n, -100, -100, 1, 1) end
-- a line centred on x at height y (its middle): text at 18 pt, a row of numbers at 26 pt, the strike line
-- of an ended status across the text's width, drawn from the left (kind 6)
function pstfCtTick(i)
	local s = pstfCt[i]
	local on, x, y, a, strike, kind, n, t1, c1, t2, c2, t3, c3, t4, c4 = PSTF_CombatText(i)
	s.on = on == 1
	if not s.on then s.a = 0 s.n = 0 return false end
	s.a, s.s, s.k, s.n = a, strike, kind, n
	s.num = kind == 3 or kind == 4
	s.t[1], s.t[2], s.t[3], s.t[4] = pstfCtStr(t1), t2, t3, t4
	s.c[1], s.c[2], s.c[3], s.c[4] = c1, c2, c3, c4
	if s.num then
		local gap, ws, total = 3, {}, 0
		for k = 1, n do
			ws[k] = pstfCtWidth(s.t[k], 26, PSTF_CT_NUMFONT)
			total = total + ws[k] + (k > 1 and gap or 0)
		end
		local x0 = x - math.floor(total / 2)
		for k = 1, 4 do
			if k <= n then
				Infinity_SetArea('pstfCtN' .. i .. '_' .. k, x0, y - 18, ws[k] + 8, 36)
				x0 = x0 + ws[k] + gap
			else
				ctHide('pstfCtN' .. i .. '_' .. k)
			end
		end
		ctHide('pstfCtT' .. i) ctHide('pstfCtSd' .. i) ctHide('pstfCtSl' .. i)
	else
		local w = pstfCtWidth(s.t[1], 18)
		local x0 = x - math.floor(w / 2)
		Infinity_SetArea('pstfCtT' .. i, x0, y - 14, w + 8, 28)
		if strike > 0 then
			local sw = math.max(1, math.floor((w + 2) * strike))
			Infinity_SetArea('pstfCtSd' .. i, x0 - 2, y - 1, sw + 2, 4)
			Infinity_SetArea('pstfCtSl' .. i, x0 - 1, y, sw, 2)
		else
			ctHide('pstfCtSd' .. i) ctHide('pstfCtSl' .. i)
		end
		for k = 1, 4 do ctHide('pstfCtN' .. i .. '_' .. k) end
	end
	return false
end
function pstfCtAlpha(i) return pstfCt[i].a end
function pstfCtGuard(world)
	local pushed = false
	for i = 1, PSTF_CTN do
		local want = world and PSTF_CombatText ~= nil and PSTF_CombatText(i) == 1
		if pstfMenuSync('PSTF_CT' .. i, want) then pushed = true end
	end
	return pushed
end
)LUA" + "`\n";
  for (int i = 1; i <= kCtLines; ++i) {
    const std::string n = std::to_string(i), c = "pstfCt[" + n + "]";
    m += "menu\n{\n\tname 'PSTF_CT" + n + "'\n\talign left top\n\tignoreEsc\n\tignoreFocus 1\n\topacity lua \"pstfCtAlpha(" + n + ")\"\n";
    m += "\tlabel\n\t{\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfCtTick(" + n + ")\"\n\t}\n";
    // text lines (white, red for criticals); the engine's text shadow as the clip's dark drop shadow
    m += "\tlabel\n\t{\n\t\tname \"pstfCtT" + n + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" + Thru(c + ".on and not " + c + ".num") + "\"\n\t\ttext lua \"" + c + ".t[1]\"\n\t\ttext style \"normal\"\n\t\ttext font \"VOLLKORN\"\n\t\ttext point 18\n"
         "\t\ttext shadow 1\n\t\ttext color lua \"" + c + ".c[1]\"\n\t\talign left center\n\t\tignoreEvents\n\t}\n";
    for (int k = 1; k <= kCtSegs; ++k) {
      const std::string ks = std::to_string(k);
      m += "\tlabel\n\t{\n\t\tname \"pstfCtN" + n + "_" + ks + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" +
           Thru(c + ".on and " + c + ".num and " + c + ".n >= " + ks) + "\"\n\t\ttext lua \"" + c + ".t[" + ks +
           "]\"\n\t\ttext style \"normal\"\n\t\ttext font \"" + kCtNumFont + "\"\n\t\ttext point 26\n\t\ttext shadow 1\n\t\ttext color lua \"" + c +
           ".c[" + ks + "]\"\n\t\talign left center\n\t\tignoreEvents\n\t}\n";
    }
    // the strike: a dark rim under a bone line
    m += Label("pstfCtSd" + n, Thru(c + ".on and " + c + ".s > 0"), "\t\tfill 16 12 10 200\n");
    m += Label("pstfCtSl" + n, Thru(c + ".on and " + c + ".s > 0"), "\t\tfill 236 232 224 255\n");
    m += "}\n";
  }
  return m;
}

// A picture-only button: `bam` at `frame` ("0", or "lua \"expr\"") stretched to its area, no clicks.
static std::string BamItem(const std::string& name, const std::string& enabled, const std::string& bam,
                           const std::string& frame) {
  return "\tbutton\n\t{\n\t\tname \"" + name + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" + enabled + "\"\n\t\tbam \"" + bam +
         "\"\n\t\tframe " + frame + "\n\t\tignoreEvents\n\t}\n";
}

std::string KeyName(int vk) {
  if (vk <= 0) return "";
  if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return std::string(1, static_cast<char>(vk));
  if (vk >= 0x70 && vk <= 0x87) return "F" + std::to_string(vk - 0x70 + 1);
  if (vk >= 0x60 && vk <= 0x69) return Txf(T::key_num, {std::to_string(vk - 0x60)});
  switch (vk) {
    case 0x08: return Tx(T::key_backspace);
    case 0x09: return Tx(T::key_tab);
    case 0x13: return Tx(T::key_pause);
    case 0x14: return Tx(T::key_caps_lock);
    case 0x21: return Tx(T::key_page_up);
    case 0x22: return Tx(T::key_page_down);
    case 0x23: return Tx(T::key_end);
    case 0x24: return Tx(T::key_home);
    case 0x2D: return Tx(T::key_insert);
    case 0x2E: return Tx(T::key_delete);
    case 0x91: return Tx(T::key_scroll_lock);
    default: break;
  }
  char b[16];
  std::snprintf(b, sizeof b, "0x%X", static_cast<unsigned>(vk));
  return Txf(T::key_code, {b});
}

std::string BuildHudMenu(bool bg3, int party_max, const std::string& mode_key, bool bar_keys, bool bar_uses) {
  const int slots = party_max > kStatusSlots ? kStatusSlots : party_max;
  std::string m = "`\nPSTF_MODE_KEY = '" + mode_key + "'\npstfBarKeyTags = " + (bar_keys ? "true" : "false") + "\npstfBarUses = " + (bar_uses ? "true" : "false") + "\nPSTF_BAR = " + std::to_string(kHudBar) + "\nPSTF_BAR_COLS = " + std::to_string(kBarCols) +
                  "\nPSTF_BAR_ROWS = " + std::to_string(kBarRows) + "\nPSTF_CARDS = " + std::to_string(kHudCards) +
                  "\nPSTF_DOTS = " + std::to_string(kHudDots) + "\nPSTF_FLOATS = " + std::to_string(kHudFloats) +
                  "\nPSTF_PARTY_MAX = " + std::to_string(party_max) + "\nPSTF_ST_SLOTS = " + std::to_string(slots) +
                  "\nPSTF_ST_ICONS = " + std::to_string(kStatusIcons) + "\nPSTF_ST_PX = " + std::to_string(kStatusPortraitPx) +
                  "\nPSTF_HOV_ICONS = " + std::to_string(kHoverIcons) + "\nPSTF_HOV_PX = " + std::to_string(kStatusHoverPx) +
                  "\nPSTF_CARD_ICONS = " + std::to_string(kCardIcons) + "\nPSTF_CARD_PX = " + std::to_string(kCardIconPx) +
                  "\nPSTF_FALLS = " + std::to_string(kCardFalls) +
                  "\npstfBg3 = " + (bg3 ? "pstfBg3Ok == true" : "false") + "\n" + kLua + kLuaBar + ActRowsLua() + kLuaBar1 + kLuaBar2 + kLuaJournal + kLuaStatus + "`\n";
  // --- the hotbar and the turn strip: their own menu, so the bar can stay up out of fights (BG3) ---
  m += "menu\n{\n\tname 'PSTF_BAR'\n\talign left top\n\tignoreEsc\n";
  m += "\tonopen \"pstfBarOpen = true pstfBarT = 0\"\n\tonclose \"pstfBarOpen = false\"\n";
  m += Label("pstfBarTick", "pstfBarMenuTick()", "");
  // The turn strip: "Action available" / "No actions left", "Attacks: N", the movement bar with
  // "23 / 31 ft" in it; End Turn.
  m += Label("pstfPanel", "pstfParty()", "\t\tfill 12 10 8 200\n");
  m += BamItem("pstfActOk", "pstfActionFree()", "PFACTOK", "0");
  m += BamItem("pstfActWait", "pstfActWaitOn()", "PFACTHG", "lua \"pstfHourglassFrame()\"");
  m += BamItem("pstfActNo", "pstfActNoOn()", "PFACTNO", "0");
  m += Label("pstfActionText", "pstfActionFree()",
             "\t\ttext lua \"pstfActionText()\"\n\t\ttext style \"normal\"\n\t\ttext color lua \"0x78E08C\"\n\t\talign left center\n");
  m += Label("pstfActionTextUsed", "pstfActionGone()",
             "\t\ttext lua \"pstfActionText()\"\n\t\ttext style \"normal\"\n\t\ttext color lua \"0x8C9AA0\"\n\t\talign left center\n");
  m += Label("pstfAttacksText", "pstfAttacksOn()",
             "\t\ttext lua \"pstfAttacksText()\"\n\t\ttext style \"normal\"\n\t\talign left center\n");
  m += BamItem("pstfMoveBack", "pstfParty()", "PFMVBAR", "0");
  m += BamItem("pstfMoveFill", "pstfParty()", "PFMVFIL", "lua \"pstfMoveFrame()\"");
  m += BamItem("pstfMoveGlass", "pstfParty()", "PFMVBAR", "1");
  m += Label("pstfMoveText", "pstfParty()",
             "\t\ttext lua \"pstfMoveText()\"\n\t\ttext style \"normal\"\n\t\ttext color lua \"0xFFFFFF\"\n\t\talign center center\n");
  m += "\tbutton\n\t{\n\t\tname \"pstfEndTurn\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfParty()\"\n"
       "\t\tbam \"PFENDTRN\"\n\t\tgreyscale lua \"pstfEndTurnOff()\"\n\t\ttooltip lua \"pstfTx('tbc.end_turn_tip')\"\n\t\taction \"PSTF_PlayerEndTurn()\"\n\t}\n";
  m += "\tbutton\n\t{\n\t\tname \"pstfMode\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfModeShown()\"\n"
       "\t\tbam \"PFMODE\"\n\t\ttooltip lua \"pstfModeTip()\"\n\t\taction \"pstfModeClick()\"\n\t}\n";
  m += Label("pstfModeText", "pstfModeShown()",
             "\t\ttext lua \"pstfModeText()\"\n\t\ttext style \"normal\"\n\t\ttext font \"VOLLKORN\"\n\t\ttext point 11\n"
             "\t\ttext shadow 1\n\t\ttext color lua \"pstfModeColor()\"\n\t\talign center center\n");
  m += "\tbutton\n\t{\n\t\tname \"pstfPageUp\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfBarPagesOn()\"\n"
       "\t\tbam \"PFPAGEUP\"\n\t\tgreyscale lua \"not pstfBarCanPrev()\"\n\t\ttooltip lua \"pstfBarPageTip()\"\n"
       "\t\taction \"pstfBarPrev()\"\n\t}\n";
  m += "\tbutton\n\t{\n\t\tname \"pstfPageDn\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfBarPagesOn()\"\n"
       "\t\tbam \"PFPAGEDN\"\n\t\tgreyscale lua \"not pstfBarCanNext()\"\n\t\ttooltip lua \"pstfBarPageTip()\"\n"
       "\t\taction \"pstfBarNext()\"\n\t}\n";
  for (int i = 1; i <= kHudBar; ++i) {
    const std::string n = std::to_string(i);
    m += Label("pstfBarBg" + n, "pstfBarOn(" + n + ")", kBarSlotFill);
    // the icon at its own aspect (pstfBarBtn), the click and tooltip on the whole square (pstfBarHit)
    m += "\tbutton\n\t{\n\t\tname \"pstfBarBtn" + n + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfBarOn(" + n +
         ")\"\n\t\tbam lua \"pstfBarIcon(" + n + ")\"\n\t\tgreyscale lua \"not pstfBarUsable(" + n + ")\"\n\t\tignoreEvents\n\t}\n";
    m += Label("pstfBarTag" + n, "pstfBarKeyTagOn(" + n + ")",
               "\t\ttext lua \"pstfBarKeyTag(" + n + ")\"\n\t\ttext style \"normal\"\n\t\ttext font \"PTSERIF\"\n\t\ttext point 10\n"
               "\t\tfill 12 10 8 190\n\t\ttext shadow 1\n\t\ttext color lua \"pstfBarKeyTagColor(" + n + ")\"\n\t\talign center center\n");
    m += Label("pstfBarUse" + n, "pstfBarUseOn(" + n + ")",
               "\t\ttext lua \"pstfBarUse(" + n + ")\"\n\t\ttext style \"normal\"\n\t\ttext font \"PTSERIF\"\n\t\ttext point 11\n"
               "\t\tfill 12 10 8 190\n\t\ttext shadow 1\n\t\ttext color lua \"pstfBarUseColor(" + n + ")\"\n\t\talign center center\n");
    m += "\tbutton\n\t{\n\t\tname \"pstfBarHit" + n + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfBarOn(" + n +
         ")\"\n\t\ttooltip lua \"pstfBarTip(" + n + ")\"\n\t\tclickable lua \"fullActionbarClickable == nil or fullActionbarClickable()\"\n"
         "\t\taction \"pstfBarClick(" + n + ")\"\n\t\tactionAlt \"pstfBarRClick(" + n + ")\"\n\t}\n";
  }
  // F1..F12 (`on`: the engine's own way to give a button a key, as its formations bar does)
  for (int f = 1; f <= 12; ++f) {
    const std::string n = std::to_string(f);
    m += "\tbutton\n\t{\n\t\tname \"pstfBarKey" + n + "\"\n\t\tarea -100 -100 1 1\n\t\tenabled \"pstfBarKeyOn(" + n +
         ")\"\n\t\ton \"F" + n + "\"\n\t\taction \"pstfBarKey(" + n + ")\"\n\t}\n";
  }
  m += "}\n";
  // --- status icons next to the portraits and the hover card ---
  m += "menu\n{\n\tname 'PSTF_STATUS'\n\talign left top\n\tignoreEsc\n\tignoreFocus 1\n";
  for (int p = 0; p < slots; ++p)
    for (int i = 1; i <= kStatusIcons; ++i) m += StatusIconItems(std::to_string(p), i);
  // BG3 hover card: no panel, shadowed serif text over the scene; the bar's bronze rim and spear-point ends
  auto text = [](const std::string& lua, int pt, const char* bgr, const char* align) {
    return "\t\ttext lua \"" + lua + "\"\n\t\ttext style \"normal\"\n\t\ttext font \"VOLLKORN\"\n\t\ttext point " +
           std::to_string(pt) + "\n\t\ttext shadow 1\n\t\ttext color lua \"" + bgr + "\"\n\t\talign " + align + "\n";
  };
  m += Label("pstfHoverName", Thru("pstfHovOn()"), text("pstfHovName()", 22, "0xE8ECF0", "left center"));
  m += Label("pstfHoverLv", Thru("pstfHovLvOn()"), text("pstfHovLv()", 14, "0xA8B4BC", "left center"));
  m += Label("pstfHoverSub", Thru("pstfHovSubOn()"), text("pstfHov.sub", 15, "0xB8C8D2", "center center"));
  m += BamItem("pstfHoverTrack", Thru("pstfHovHpOn()"), "PFHPBAR", "0");
  m += BamItem("pstfHoverFill", Thru("pstfHovHpOn()"), "PFHPFIL", "lua \"pstfHovHpFrame()\"");
  m += BamItem("pstfHoverGlass", Thru("pstfHovHpOn()"), "PFHPBAR", "1");
  m += Label("pstfHoverHp", Thru("pstfHovHpOn()"), text("pstfHovHp()", 14, "0xF4F4F4", "center center"));
  m += Label("pstfHoverHit", Thru("pstfHovHitOn()"), text("pstfHovHit()", 20, "0xF4F4F4", "left center"));
  for (int i = 1; i <= kHoverIcons; ++i) {
    m += StatusIconItems("-1", i);
    const std::string n = std::to_string(i);
    m += Label("pstfHovIN" + n, Thru("pstfStOn(-1, " + n + ")"), text("pstfHovIconName(" + n + ")", 14, "0xD8E0E6", "left center"));
  }
  m += "}\n";
  // --- the fight overlay ---
  m += "menu\n{\n\tname 'PSTF_TBC'\n\talign left top\n\tignoreEsc\n";
  m += "\tonopen \"pstfTbcOpen = true\"\n\tonclose \"pstfTbcOpen = false\"\n";
  m += Label("pstfPathLabel", Thru("pstfPathLabelOn()"), text("pstfPathText()", 17, "pstfPathColor()", "center center"));
  m += Label("pstfPathAoo", Thru("pstfPathAooOn()"),
             "\t\ttext lua \"pstfTx('tbc.aoo')\"\n\t\ttext style \"normal\"\n\t\ttext shadow 1\n"
             "\t\ttext color lua \"0x4A5AE8\"\n\t\talign center center\n");
  for (int i = 1; i <= kHudFloats; ++i) {
    const std::string n = std::to_string(i);
    m += Label("pstfFloat" + n, Thru("pstfFloatOn(" + n + ")"),
               "\t\ttext lua \"pstfFloatText(" + n + ")\"\n\t\ttext style \"label\"\n\t\ttext color lua \"0xFFFFFF\"\n\t\talign center center\n");
  }
  // the turn order's panel: dark umber with a thin burgundy rim (BG3), bronze scrollwork at both ends (PFSTRIP)
  m += BamItem("pstfStripL", "pstfStripOn()", "PFSTRIP", "0");
  m += BamItem("pstfStripR", "pstfStripOn()", "PFSTRIP", "1");
  for (int i = 1; i <= kHudCards; ++i) {
    const std::string n = std::to_string(i), on = "pstfCardOn(" + n + ")";
    // the active card: ivory frame; the others a thin rim, steel blue for allies, burgundy for foes
    m += Label("pstfCardFrame" + n, "pstfCardActive(" + n + ")", "\t\tfill 238 230 210 255\n");
    // acts now too, a click gives it the orders: a bronze rim
    m += Label("pstfCardRimF" + n, "pstfCardFriend(" + n + ") and not pstfCardActive(" + n + ") and not pstfCardReady(" + n + ")", "\t\tfill 58 78 102 255\n");
    m += Label("pstfCardRimR" + n, "pstfCardReady(" + n + ")", "\t\tfill 214 160 72 255\n");
    m += Label("pstfCardRimE" + n, "pstfCardFoe(" + n + ") and not pstfCardActive(" + n + ")", "\t\tfill 112 32 38 255\n");
    m += Label("pstfCardBgF" + n, "pstfCardFriend(" + n + ")", "\t\tfill 14 18 26 245\n");
    m += Label("pstfCardBgE" + n, "pstfCardFoe(" + n + ")", "\t\tfill 26 12 12 245\n");
    m += Label("pstfCardImg" + n, "pstfCardHasImage(" + n + ") and " + on,
               "\t\tmosaic lua \"pstfCardImage(" + n + ")\"\n\t\talign center center\n");
    // grey: had its turn this round, or cannot act (card_fx.h CardGreyWhy). The engine draws a mosaic with fixed flags
    // (drawItem: CVidDrawable::Render 0x1008001), so `greyscale` does not reach it: a light grey wash instead, which is
    // what BG3's waiting cards look like (washed out, low contrast)
    m += Label("pstfCardGrey" + n, "pstfCardGrey(" + n + ")", "\t\tfill 128 126 122 175\n");
    m += Label("pstfCardTxt" + n, on + " and not pstfCardHasImage(" + n + ")",
               "\t\ttext lua \"pstfCardName(" + n + ")\"\n\t\ttext style \"normal\"\n\t\talign center center\n");
    m += Label("pstfCardRed" + n, on, "\t\tfill 156 22 38 170\n");
    m += Label("pstfCardDim" + n, "pstfCardDone(" + n + ")", "\t\tfill 0 0 0 140\n");
    m += Label("pstfCardBarF" + n, "pstfCardBarF(" + n + ")", "\t\tfill 64 176 222 255\n");
    m += Label("pstfCardBarE" + n, "pstfCardBarE(" + n + ")", "\t\tfill 206 52 44 255\n");
    m += BamItem("pstfCardTri" + n, "pstfCardActive(" + n + ")", "PFCARDTR", "0");
    for (int k = 1; k <= kCardIcons; ++k) m += StatusIconItems(std::to_string(100 + i), k);
    // a click on the card centres the camera on that combatant
    m += "\tbutton\n\t{\n\t\tname \"pstfCardBtn" + n + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"" + on +
         "\"\n\t\ttooltip lua \"pstfCardName(" + n + ")\"\n\t\taction \"pstfCardClick(" + n + ")\"\n\t}\n";
  }
  // Attack die panel: "[d20] + 3 = 17" over the verdict; dark umber, bronze rim. The die item draws the GL d20 in
  // the menu's own order (after the panel's fill, under the text).
  {
    auto dtext = [](const std::string& lua, int pt, const std::string& colour, const char* align) {
      return "\t\ttext lua \"" + lua + "\"\n\t\ttext style \"normal\"\n\t\ttext font \"VOLLKORN\"\n\t\ttext point " +
             std::to_string(pt) + "\n\t\ttext shadow 1\n\t\ttext color lua \"" + colour + "\"\n\t\talign " + align + "\n";
    };
    m += Label("pstfDiceRim", "pstfDiceOn()", "\t\tfill 120 92 52 220\n");
    m += Label("pstfDiceBg", "pstfDiceOn()", "\t\tfill 22 16 11 225\n");
    m += Label("pstfDiceTitle", "pstfDiceOn()", dtext("pstfDiceTitle()", 13, "0xA8BCCC", "left center"));
    m += "\tbutton\n\t{\n\t\tname \"pstfDiceDie\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfDiceOn()\"\n\t\tbam \"PFD20\"\n"
         "\t\tframe lua \"pstfDiceDieFrame()\"\n\t\tignoreEvents\n\t}\n";
    m += Label("pstfDiceSum", "pstfDiceLanded()", dtext("pstfTbc.dsum or ''", 20, "0xCCE4F0", "left center"));
    m += Label("pstfDiceResult", "pstfDiceLanded()", dtext("pstfTbc.dresult or ''", 13, "pstfDiceColor()", "left center"));
  }
  m += Label("pstfTitle", Thru("pstfTbc.on"),
             "\t\ttext lua \"pstfTitle()\"\n\t\ttext style \"label\"\n\t\talign center center\n");
  m += Label("pstfMsg", Thru("pstfMsgOn()"),
             "\t\ttext lua \"pstfMsg()\"\n\t\ttext style \"label\"\n\t\talign center center\n");
  m += "}\n";
  // --- a maneuver's description (right-click on its hotbar button): the game's SPELL_DESCRIPTION panel ---
  m += "menu\n{\n\tname 'PSTF_DESC'\n\talign center center\n\tmodal\n\tpopupSound 1\n"
       "\tlabel\n\t{\n\t\tarea 0 0 750 580\n\t\tmosaic popup1\n\t}\n"
       "\tlabel\n\t{\n\t\tarea 140 136 88 88\n\t\ticon lua \"pstfDesc.icon\"\n\t}\n"
       "\tlabel\n\t{\n\t\tarea 137 132 94 98\n\t\tmosaic \"ITMVIG\"\n\t}\n"
       "\tlabel\n\t{\n\t\tarea 606 74 51 50\n\t\tmosaic \"ITMVIGSM\"\n\t}\n"
       "\tlabel\n\t{\n\t\tarea 609 77 46 46\n\t\ticon lua \"pstfDesc.icon\"\n\t}\n"
       "\tlabel\n\t{\n\t\tarea 284 79 266 42\n\t\ttext lua \"pstfDesc.name\"\n\t\ttext style \"label\"\n\t}\n"
       "\ttext\n\t{\n\t\tarea 294 140 412 336\n\t\ttext lua \"pstfDesc.text\"\n\t\ttext style \"normal_parchment\"\n"
       "\t\tscrollbar 'cgscrl1'\n\t}\n"
       "\tbutton\n\t{\n\t\ton escape\n\t\tarea 577 497 138 56\n\t\ttext \"DONE_BUTTON\"\n\t\ttext style \"button\"\n"
       "\t\tbam normbutt\n\t\taction \"Infinity_PopMenu('PSTF_DESC')\"\n\t}\n}\n";
  return m;
}

// A dead card falling (card_fx.h): its own menu so the whole card fades with the menu's opacity. Menu opacity fades
// BAMs and text, not fills or mosaics: while the card still stands (red rising, holding) it is the row's own pieces;
// once it falls only the crimson face and rim (PFCARDRD) are left, and those fade. The mouse goes through.
std::string BuildCardFallMenu() {
  std::string m;
  for (int k = 1; k <= kCardFalls; ++k) {
    const std::string n = std::to_string(k), whole = Thru("pstfFallWhole(" + n + ")");
    m += "menu\n{\n\tname 'PSTF_CFALL" + n + "'\n\talign left top\n\tignoreEsc\n\tignoreFocus 1\n\topacity lua \"pstfFallAlpha(" + n +
         ")\"\n";
    m += Label("pstfFallRimF" + n, whole + " and pstfFallFriend(" + n + ")", "\t\tfill 58 78 102 255\n");
    m += Label("pstfFallRimE" + n, whole + " and pstfFallFoe(" + n + ")", "\t\tfill 112 32 38 255\n");
    m += Label("pstfFallBg" + n, whole, "\t\tfill 20 12 12 245\n");
    m += Label("pstfFallImg" + n, whole + " and pstfFallHasImage(" + n + ")",
               "\t\tmosaic lua \"pstfFallImage(" + n + ")\"\n\t\talign center center\n");
    m += BamItem("pstfFallRed" + n, Thru("pstfFallOn(" + n + ")"), "PFCARDRD", "0");
    m += BamItem("pstfFallRim" + n, Thru("pstfFallOn(" + n + ") and not pstfFallWhole(" + n + ")"), "PFCARDRD", "1");
    m += "}\n";
  }
  return m;
}

namespace {
void AppendEscaped(std::string* s, const std::string& val) {
  for (char c : val)
    if (c != '"' && c != '\\' && c != '\n') *s += c;
}
void AppendIcons(std::string* s, const std::vector<StatusIconView>& icons) {
  char b[160];
  *s += "{";
  for (const StatusIconView& v : icons) {
    *s += "{b=\"";
    AppendEscaped(s, v.bam);
    if (!v.label.empty()) {
      *s += "\",t=\"";
      AppendEscaped(s, v.label);
    }
    std::snprintf(b, sizeof b, "\",n=%d,r=%d,d=%s,fit={%d,%d,%d,%d},f={", v.name_ref, v.rounds, v.debuff ? "true" : "false",
                  v.fit.x, v.fit.y, v.fit.w, v.fit.h);
    *s += b;
    for (const Rect& r : v.frame) {
      std::snprintf(b, sizeof b, "%d,%d,%d,%d,", r.x, r.y, r.w, r.h);
      *s += b;
    }
    *s += "}},";
  }
  *s += "}";
}
}  // namespace

std::string BuildCardsLua(const std::vector<HudCard>& cards) {
  std::string s = "{";
  char b[256];
  for (const HudCard& c : cards) {
    std::snprintf(b, sizeof b, "{id=%d,best=%d,pic='%s',name=%d,hp=%d,maxhp=%d,foe=%s,active=%s,done=%s,str=\"", c.id,
                  c.bestiary, c.picture.c_str(), c.name_ref, c.hp, c.max_hp, c.foe ? "true" : "false",
                  c.active ? "true" : "false", c.done ? "true" : "false");
    s += b;
    AppendEscaped(&s, c.name);
    std::snprintf(b, sizeof b, "\",red=%.3f,grey=%s,dim=%s,dying=%s,fall=%.3f,da=%.3f,slot=%.3f,big=%.3f,wait=%s,ready=%s,sw=%s,st=", c.red,
                  c.grey ? "true" : "false", c.dim ? "true" : "false", c.dying ? "true" : "false", c.fall, c.alpha, c.slot, c.big,
                  c.wait ? "true" : "false", c.ready ? "true" : "false", c.can_switch ? "true" : "false");
    s += b;
    AppendIcons(&s, c.icons);
    s += "},";
  }
  return s + "}";
}

std::string BuildStatusLua(const std::vector<std::vector<StatusIconView>>& party, const HoverView& h) {
  std::string s = "pstfStat = {";
  for (size_t p = 0; p < party.size(); ++p) {
    s += "[" + std::to_string(p) + "]=";
    AppendIcons(&s, party[p]);
    s += ",";
  }
  char b[256];
  std::snprintf(b, sizeof b,
                "} pstfHov = {on=%s,card=%s,fight=%s,name=%d,hp=%d,max=%d,foe=%s,chance=%d,ac=%d,needs=%d,lv=%d,aim=%s,cx=%d,cy=%d,pw=%d,sub=\"",
                h.on ? "true" : "false", h.card ? "true" : "false", h.fight ? "true" : "false", h.name_ref, h.hp, h.max_hp, h.foe ? "true" : "false",
                h.chance, h.ac, h.needs, h.level, h.aim ? "true" : "false", h.cur_x, h.cur_y, h.px_w);
  s += b;
  AppendEscaped(&s, h.sub);
  s += "\",str=\"";
  AppendEscaped(&s, h.name);
  s += "\",icons=";
  AppendIcons(&s, h.icons);
  s += "}";
  return s;
}

std::string BuildHudLua(const HudView& v) {
  std::string s = "pstfTbc = {on=";
  s += v.on ? "true" : "false";
  char b[256];
  std::snprintf(b, sizeof b, ",round=%u,slot=%d,party=%s,move=%.2f,maxMove=%.2f,used=%s,acting=%s,pathFt=%d,lx=%d,ly=%d,aoo=%s,far=%s",
                v.round, v.slot, v.party_turn ? "true" : "false", v.move_ft, v.max_ft,
                v.action_used ? "true" : "false", v.acting ? "true" : "false", v.path_ft, v.label_x,
                v.label_y, v.provokes ? "true" : "false", v.too_far ? "true" : "false");
  s += b;
  auto str = [&](const char* key, const std::string& val) {
    s += ",";
    s += key;
    s += "=\"";
    AppendEscaped(&s, val);
    s += "\"";
  };
  std::snprintf(b, sizeof b, ",atk=%d,atkRound=%d,locked=%s,busy=%s,canEnd=%s,ini=%s,hideJournal=%s,movesOnly=%s", v.attacks_left,
                v.attacks_round, v.locked ? "true" : "false", v.busy ? "true" : "false", v.can_end ? "true" : "false",
                v.init_roll ? "true" : "false", v.hide_journal ? "true" : "false", v.moves_only ? "true" : "false");
  s += b;
  s += ",sw={";
  for (int p : v.switch_to) s += "[" + std::to_string(p) + "]=true,";
  s += "}";
  s += ",floats={";
  for (const HudFloat& f : v.floats) {
    std::snprintf(b, sizeof b, "{x=%d,y=%d,t=\"", f.x, f.y);
    s += b;
    AppendEscaped(&s, f.text);
    s += "\"},";
  }
  s += "}";
  std::snprintf(b, sizeof b, ",dice=%s,dlanded=%s,dgood=%s,dlook=%d,dalpha=%.2f,dact=%d,dtgt=%d", v.dice ? "true" : "false",
                v.dice_landed ? "true" : "false", v.dice_good ? "true" : "false", v.dice_look, v.dice_alpha,
                v.dice_actor_ref, v.dice_target_ref);
  s += b;
  str("pv", v.preview_block);
  str("dastr", v.dice_actor);
  str("dtstr", v.dice_target);
  str("dsum", v.dice_sum);
  str("dresult", v.dice_result);
  str("msg", v.msg);
  s += ",cards=" + BuildCardsLua(v.cards);
  auto list = [&](const char* key, const std::vector<int>& xs) {
    s += ",";
    s += key;
    s += "={";
    for (size_t i = 0; i < xs.size(); ++i) s += (i ? "," : "") + std::to_string(xs[i]);
    s += "}";
  };
  list("dots", v.dots);
  list("rdots", v.red_dots);
  s += "}";
  return s;
}

}  // namespace pstf::tbc
