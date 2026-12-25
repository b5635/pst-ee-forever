-- SPDX-License-Identifier: GPL-2.0-or-later
-- (repro draft)
local n, tno = 0, nil
local items = {'BANDAGE', 'CRATCHRM', 'CLOTCHRM', 'HEARCHRM', 'BLOOCHRM'}
local function say(m) PSTF_Note('bar_items: ' .. m) end
local at, k0 = nil, nil
function pstfTestTick()
	n = n + 1
	if n == 5 then
		tno = PSTF_PartyId(0)
		PSTF_SetHp(tno, 50, 400)
	end
	if n == 90 then if pstfOnly then Infinity_OnPortraitLClick(0) else game:SelectAll() end end
	if n == 120 then
		for k, e in ipairs(pstfBar) do say(string.format('%d row %d slot %s scroll %s %s on=%s tip=%s', k, e.row, tostring(e.slot), tostring(e.scroll), e.icon, tostring(e.on), tostring(e.tip))) end
	end
	local t = n - 130
	if t < 0 then return end
	local i, p = math.floor(t / 150) + 1, t % 150
	if i > 10 then say('ok') pstfTestTick = nil return end
	local nth = 0
	for k, e in ipairs(pstfBar) do if e.row == 3 then nth = nth + 1 if nth == (i - 1) % 5 + 1 then k0 = k end end end
	if not k0 then return end
	local e = pstfBar[k0]
	if p == 0 then
		PSTF_SetHp(tno, 50, 400)
		pstfBarPage = math.floor((k0 - 1) / pstfBarPerPage()) + 1
	elseif p == 10 then
		local kk = k0 - (pstfBarPage - 1) * pstfBarPerPage()
		local x, y, w, h = Infinity_GetArea('pstfBarHit' .. kk)
		say(string.format('click %d (%s, %s) at %s,%s state %d', k0, e.icon, tostring(e.tip), tostring(x), tostring(y), game:GetState()))
		PSTF_Input('move ' .. math.floor(x + w / 2) .. ' ' .. math.floor(y + h / 2) .. '; wait 200; click 1')
	elseif p == 30 then
		say(string.format('after the click: state %d icon %d action %s', game:GetState(), game:GetIconIndex(), tostring(PSTF_Action(tno))))
		if game:GetState() ~= 0 then
			local x, y = PSTF_ObjectPoint(tno)
			PSTF_Input('world ' .. x .. ' ' .. y .. '; wait 250; click 1')
		end
	elseif p == 145 then
		say(string.format('RESULT %d %s hp %s state %d', i, e.icon, tostring(select(3, PSTF_SpritePos(tno, 1))), game:GetState()))
		PSTF_Status(tno)
		game:SetState(0) game:SetIconIndex(0)
	end
end
