-- scenario: save=000000990 env=PSTF_TBC_NOFIGHT=1 timeout=120
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S191c ([tbc] hide_banner): Annah tries to hide with an enemy in sight, which always fails: the die over her says "Hide Failed".
-- With hide_banner off (switched live) the same try shows no die. Then the option goes back on.
S.maxFrames = 700
local foe, annah, n0, bad0 = 0x180018, -1, 0, 0
local function counts() local _, good, bad = PSTF_SaveBanner() return good + bad, bad end
S.steps[3] = function()
	annah = S.find('Annah')
	if annah == -1 then return S.fail('no Annah') end
	PSTF_RogueStealth(0)
	if game and game:GetPartyAI() then game:ToggleAI() end
	PSTF_SetHp(foe, 3000, 3000) S.near(foe, 60, 20) PSTF_MakeEnemy(foe)
end
S.steps[40] = function() n0, bad0 = counts() PSTF_EvalAs(annah, 'Hide()', 1) end
S.steps[52] = function()
	local n, bad = counts()
	if n ~= n0 + 1 or bad ~= bad0 + 1 then S.issue('no banner for the failed try') end
	local on, _, _, _, _, good, text = PSTF_SaveBanner(1)
	S.note(string.format('banner on %s, good %s: %s', tostring(on), tostring(good), tostring(text)))
end
S.steps[260] = function() PSTF_OptSet('tbc.hide_banner', 0) n0 = counts() PSTF_EvalAs(annah, 'Hide()', 1) end
S.steps[275] = function()
	if counts() ~= n0 then S.issue('hide_banner off still shows the die') end
	PSTF_OptSet('tbc.hide_banner', 1)
	return S.finish('hide banner')
end
