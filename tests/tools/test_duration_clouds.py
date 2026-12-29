# SPDX-License-Identifier: GPL-2.0-or-later
"""F-19/D2 static guards for the CProjectileArea cloud fix.

The behavioural A/B is duration row 56 (Acid Storm) and the game log's `area cloud ... pulses at its turn start`;
these cheap checks keep the hook, the class vtable pre-hook and the Windows offsets from regressing. The first
attempt wrote the Linux offsets (+0x3E2/+0x3E0/+0x3DA) on Windows, where the fields are 0xC higher, so the cloud
pulsed in the cast turn and the gate looked as if it had missed the first update. The gate is deliberately
Acid Storm's base CProjectileArea only (pulse reload 100): holding Hold Undead/Tasha's left their resolving
onsets pending and made the all-spells suite hit the spell hold cap.
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TBC = open(os.path.join(ROOT, "src", "modules", "tbc", "tbc_module.cpp"), encoding="utf8").read()
COMBAT = open(os.path.join(ROOT, "src", "engine", "combat.cpp"), encoding="utf8").read()
SYMS = open(os.path.join(ROOT, "src", "engine", "symbols.h"), encoding="utf8").read()
LSYMS = open(os.path.join(ROOT, "tools", "linux_symbols.tsv"), encoding="utf8").read()


def test_tbc_holds_area_clouds_and_pulses_them_at_the_victim_turn():
  assert "engine::WatchAreaProjectiles();" in TBC
  assert "engine::CloudHold(proj)) return true;" in TBC
  assert "PulseCloudsOn(next);" in TBC
  assert TBC.count("if (engine::IsAreaCloud(o.id)) continue;") >= 2


def test_cloud_engine_uses_the_timer_and_original_update():
  assert "CloudHold(int32_t projectile)" in COMBAT
  assert "CloudPulseOn(int32_t projectile)" in COMBAT
  assert "kOffAreaPulseTimer" in COMBAT
  assert "WatchAreaProjectiles" in COMBAT
  assert "HookVtable(sym::kVaAreaVtbl0)" in COMBAT
  assert "kVaAreaVtbl5" not in COMBAT  # the subclasses are left to WatchProjectiles (all-spells suite)
  assert "R<uint16_t>(p + sym::kOffAreaPulseReload) == 100" in COMBAT


def test_area_cloud_windows_offsets_are_the_disassembly_values():
  # win 1402622A4..140262319: 3EEh timer, 3ECh reload, 3E6h no-target left; Linux has 3E2h/3E0h/3DAh.
  assert "kOffAreaPulseLeft = 0x3E6, kOffAreaPulseReload = 0x3EC, kOffAreaPulseTimer = 0x3EE" in SYMS
  for name, value in (("kOffAreaPulseLeft", "0x3DA"), ("kOffAreaPulseReload", "0x3E0"),
                      ("kOffAreaPulseTimer", "0x3E2")):
    assert ("\t%s\t%s\t" % (name, value)) in LSYMS
  for n in range(6):
    assert ("va\tAreaVtbl%d\t" % n) in LSYMS
