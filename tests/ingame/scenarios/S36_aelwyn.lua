-- scenario: save=000700130 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S36 Aelwyn (AR0600): attacked in a fight -> FloatMessage, SetGlobal, Dialogue(Player1). The dialogue starts (she
-- walks up over turns), then the fight goes on. In this save she already runs 0600AEL2 (0600AELN's
-- Global(Aelwyn,3) block changes it), whose AttackedBy sets AR0600 Attack_Nemelle, not Attack_Aelwyn (vanilla:
-- a copy of Nemelle's script line). A probe showed the read works (her own SetGlobal of Attack_Aelwyn reads 1).
S.talker{name = 'Aelwyn', provoke = false, expect = {{'Attack_Nemelle', 'AR0600', 1}}}
