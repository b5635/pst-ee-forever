# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/duration_list.py sorts every timed effect into the classes of docs/DURATION_AUDIT_PLAN.md: its rules must stay
the turn-based code's (round_rules.h), and known spells must land in the class their plan row says."""
import importlib.util, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import needs  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
_spec = importlib.util.spec_from_file_location("duration_list", os.path.join(ROOT, "tools", "duration_list.py"))
dl = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(dl)
RULES = open(os.path.join(ROOT, "src", "modules", "tbc", "round_rules.h"), encoding="utf8").read()


def test_presentation_opcodes_match_round_rules():
  body = re.search(r"bool IsPresentationOpcode\(int op\) \{(.*?)return true;", RULES, re.S)[1]
  assert {int(x) for x in re.findall(r"case (\d+):", body)} == dl.PRESENTATION


def test_round_and_thresholds_match_round_rules():
  assert re.search(r"kRoundTicks5s = (\d+);", RULES)[1] == str(dl.ROUND_TICKS)
  assert "left >= kRoundTicks5s + kRoundTicks5s / 2" in RULES
  assert "left < kRoundTicks5s - 3" in RULES  # IsMomentPicture


def test_classes_of_known_spells():
  # (op, timing, duration) from tests/unit/spell_table.h
  assert dl.classify(130, 0, 30) == ("timed", "R1")           # Blessing, 30 s
  assert dl.classify(109, 0, 10) == ("disable", "R8")         # Chromatic Orb's paralysis
  assert dl.classify(378, 0, 70) == ("periodic", "R4")        # Prayer's aura
  assert dl.classify(375, 4, 30) == ("attached", "R5")        # Shield
  assert dl.classify(375, 1, 0) == ("attached", "R5")         # Armor (until destroyed)
  assert dl.classify(12, 10, 30) == ("timed", "R1")           # timing 10 is limited in ticks, not a delay


def test_onset_kinds_follow_onset_resolves_now():
  # delays in ticks (DELAY_IN_TICKS): the thresholds of round_rules.h OnsetResolvesNow
  dl.DELAY_IN_TICKS = True
  for t, want in ((3, "onset-now"), (35, "onset-now"), (60, "onset-now"), (75, "onset-round"), (100, "onset-now"),
                  (112, "onset-round"), (150, "onset-round")):
    assert dl.classify(12, 4, t) == (want, "R2"), t


def test_presentation_and_equipped():
  assert dl.classify(369, 4, 5) == ("pres-delayed", "R3")     # Aid's sparkle 5 s later
  assert dl.classify(369, 0, 1) == ("pres-moment", "R3")      # a 1 s sparkle (15 ticks)
  assert dl.classify(370, 0, 15) == ("pres-lasting", "R3")    # Swarm Curse's 15 s picture
  assert dl.classify(54, 2, 0) == (None, None)                # an equipped THAC0 bonus
  assert dl.classify(17, 1, 0) == (None, None)                # an instant heal
  assert dl.classify(146, 1, 0) == (None, None)               # a cast-spell feature: the spell has its own rows


@needs.game
def test_the_game_has_timed_rows_of_every_kind():
  rs = dl.rows()
  kinds = {r[0] for r in rs}
  assert {"player", "item"} <= kinds
  assert any(r[1] == "SPWI212" and r[7] == "pres-lasting" for r in rs)  # Swarm Curse's op 370 15 s
  assert any(r[1] == "SPPR101" and r[3] == 130 and r[7] == "timed" for r in rs)
