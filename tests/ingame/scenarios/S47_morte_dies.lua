-- scenario: save=000700083 env=PSTF_TBC_AUTOPARTY=1 timeout=700
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S47 Morte dies mid-fight (HP 1, AR0403): he leaves the fight, the turn order goes on, no stuck turn.
-- Morte dies of a damage effect mid-fight (the thug may never swing at him): op 12, 20 crushing.
S.steps[150] = function() if S.caster then PSTF_EvalAs(S.caster, 'ChangeStat(Myself,THAC0,1,SET)') end end
S.steps[200] = function() local m = S.find('Morte') if m ~= -1 then PSTF_SetHp(m, 1, 1) S.note(string.format('Morte %X at 1 HP', m)) end end
S.steps[700] = function() local m = S.find('Morte') if m ~= -1 then PSTF_StatusFxApply(m, 12, 20, 0, 0) S.note('Morte takes 20 damage') end end
S.brawl{name = 'Starved Dog Barking Thug', provoke = false, hp = 200, maxFrames = 9000}
