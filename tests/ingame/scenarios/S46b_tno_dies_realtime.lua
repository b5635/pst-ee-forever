-- scenario: save=000700083 env=PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S46b A/B for S46 in real time (no fights): the Nameless One at 1 HP takes 20 damage (op 12).
-- Notes his HP and position every 60 frames: what vanilla does after his death here (gets up in place, or the
-- Mortuary) and how long it takes. Turn-based (S46): dead at hp 0, healed +51 about 4 s later, rejoined the fight.
local thug, tno, died, last = nil, nil, nil, nil
S.maxFrames = 2400
S.steps[2] = function()
	thug = S.find('Starved Dog Barking Thug')
	tno = S.tno()
	if thug == -1 then return S.fail('thug not found') end
	PSTF_EvalAs(thug, 'ChangeStat(Myself,THAC0,1,SET)', 1)
	PSTF_SetHp(thug, 200, 200)
end
S.steps[10] = function()
	PSTF_SetHp(tno, 1, 1)
	PSTF_StatusFxApply(tno, 12, 20, 0, 0)  -- 20 crushing damage (a scripted Attack on him never started here)
	S.note('protagonist at 1 HP takes 20 damage')
end
function S.tick(frame)
	if not tno or frame < 12 then return end
	local _, _, hp = PSTF_Stats(tno)
	local x, y = PSTF_SpritePos(tno)
	if hp == 0 and not died then died = frame S.note(string.format('protagonist dead at frame %d', frame)) end
	local line = string.format('hp %s at %s,%s', tostring(hp), tostring(x), tostring(y))
	if frame % 60 == 0 or line ~= last then S.note(string.format('frame %d: %s', frame, line)) last = line end
	if died and frame > died + 1500 then return S.finish('watched 1500 frames after the death') end
end
