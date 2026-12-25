# SPDX-License-Identifier: GPL-2.0-or-later
"""docs/TBC_COVERAGE_PLAN.md: every non-creature script block, creature-script spawn/override/..., hour-scheduled
actor and dialogue action that can act during a turn-based fight has a scenario or an n/a reason in
docs/world_cover.tsv (tools/world_scripts.py cover), and every scenario named there is in the plan.
Needs the installed game (PST:EE 3.2.2 + PST-UB-Reloaded)."""
import importlib.util, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
_spec = importlib.util.spec_from_file_location("world_scripts", os.path.join(ROOT, "tools", "world_scripts.py"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import installed_mods
import needs

needs.skip_module_without_game()

ws = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ws)


def test_inventory_counts():
    # survey 2026-11-28 (docs/TBC_COVERAGE_PLAN.md "Inventory"); a mod that changes scripts changes these
    kinds = {}
    for _bid, _s, ow, _c, _t, _a in ws.blocks():
        for k in {o.split("@")[0].split("<")[0] for o in ow}:
            kinds[k] = kinds.get(k, 0) + 1
    installed_mods.check_counts(kinds, {"area": 673, "trap": 177, "info": 4, "door": 20, "box": 23, "global": 2, "cut": 341,
                                        "cre": 4924})
    assert sum(1 for f in ws.area_features() if f[2] == "SCHEDULE") == 90
    assert len(ws.dlg_actions()) == 10560


def test_everything_covered():
    rules = ws.load_cover()
    miss = [line for line, _k in ws.cover_items() if not any(rx.search(line) for rx, _t in rules)]
    assert miss == [], "uncovered:\n" + "\n".join(m[:200] for m in miss[:20])


def test_cover_scenarios_are_in_the_plan():
    plan = open(os.path.join(ROOT, "docs", "TBC_COVERAGE_PLAN.md"), encoding="utf-8").read()
    old = open(os.path.join(ROOT, "docs", "SCENARIO_TEST_PLAN.md"), encoding="utf-8").read()
    for _rx, target in ws.load_cover():
        for sid in re.findall(r"\bS\d+\b", target):
            assert re.search(r"^\| %s \|" % sid, plan + "\n" + old, re.M), sid + " named in world_cover.tsv, not in a plan table"


# ---- part 2: engine features (tools/tbc_coverage.py, docs/tbc_cover.tsv)
_spec2 = importlib.util.spec_from_file_location("tbc_coverage", os.path.join(ROOT, "tools", "tbc_coverage.py"))
tc = importlib.util.module_from_spec(_spec2)
_spec2.loader.exec_module(tc)


def test_engine_inventory_counts():
    # survey 2026-11-28 (docs/TBC_COVERAGE_PLAN.md part 2); a mod or a new economy class changes these
    n = {k: len(f()) for k, f in tc.KINDS.items() if k not in ("option", "ini")}
    installed_mods.check_counts(n, {"action": 159, "trigger": 80, "opcode": 131, "spell": 168, "item": 703, "proj": 20,
                                    "state": 42, "keymap": 155})


def test_installed_mods_reads_a_weidu_log():
    log = ("// Log of Currently Installed WeiDU Mods\n~PST-UB-RELOADED\\PST-UB-RELOADED.TP2~ #0 #0 // x\n"
           "~SETUP-PST_REVOICED.TP2~ #0 #0 // y\n// Recently Uninstalled: ~GONE\\GONE.TP2~ #0 #0 // z\n~A/PST_Encounters.tp2~ #0 #4\n")
    assert installed_mods.parse(log) == {"PST-UB-RELOADED", "SETUP-PST_REVOICED", "PST_ENCOUNTERS"}


def test_engine_everything_covered():
    rules = tc.load_cover()
    miss = [line for _k, line in tc.all_items() if not any(rx.search(line) for rx, _t in rules)]
    assert miss == [], "uncovered:\n" + "\n".join(m[:200] for m in miss[:20])


def test_engine_cover_scenarios_are_in_the_plan():
    plan = open(os.path.join(ROOT, "docs", "TBC_COVERAGE_PLAN.md"), encoding="utf-8").read()
    old = open(os.path.join(ROOT, "docs", "SCENARIO_TEST_PLAN.md"), encoding="utf-8").read()
    for _rx, target in tc.load_cover():
        for sid in re.findall(r"\bS\d+\b", target):
            assert re.search(r"^\| %s \|" % sid, plan + "\n" + old, re.M), sid + " named in tbc_cover.tsv, not in a plan table"
