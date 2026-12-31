-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=2 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S192b ([gameplay] weapon_actions): the party (its own AI) and a band of thugs fight it out. Both sides pick weapon actions by
-- themselves. Checks: at least three were chosen and swung, no turn got stuck (lib.lua). combat.log has
-- each choice ("AI ... weighs cleave 2.10 (2 left), ..."). Use a save with Ignus,
-- Morte and Nordom in the party (-Save) to see theirs.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.weapon_actions=0' must fail it.
--   tools\scenario.ps1 -Id S192b
S.maxFrames = 6000
local foes = {}
local function ai() local _, _, _, n = PSTF_WeaponActs(S.tno()) local t = {} for v in string.gmatch(n, '(%d+)') do t[#t + 1] = tonumber(v) end return t[10], t[2] end
S.steps[4] = function() for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 300, 300) end end end
for k, d in ipairs({{90, 40}, {-90, 40}, {110, -30}, {130, 60}}) do
	S.steps[8 + k * 8] = function() foes[k] = S.ids() S.spawn('ATHUG', d[1], d[2]) end
	S.steps[14 + k * 8] = function()
		local id = S.newIn(foes[k])
		if id ~= -1 then foes[k] = id PSTF_SetHp(id, 120, 120) else S.issue('a thug did not appear') end
	end
end
-- hostile only once all four are there: a fight holds whoever creates the next one
S.steps[56] = function() for _, id in ipairs(foes) do if type(id) == 'number' and id ~= -1 then PSTF_MakeEnemy(id) end end end
S.tick = function(frame, cur)
	if frame < 60 or frame % 60 ~= 0 then return end
	local chosen, swung = ai()
	if frame % 600 == 0 then S.note(string.format('%d chosen by the AI, %d swung', chosen, swung)) end
	if chosen >= 3 and swung >= 3 then return S.finish(string.format('%d chosen, %d swung', chosen, swung)) end
	if frame >= S.maxFrames - 60 then S.issue(string.format('only %d chosen, %d swung', chosen, swung)) S.finish('time') end
end
