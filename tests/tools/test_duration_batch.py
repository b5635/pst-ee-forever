# SPDX-License-Identifier: GPL-2.0-or-later
"""The duration batch runner parses the runbook's 66 rows and skips the ones the runbook marks blocked."""
import importlib.util
import os
import subprocess

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

_spec = importlib.util.spec_from_file_location("duration_batch", os.path.join(ROOT, "tools", "duration_batch.py"))
db = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(db)


def test_reads_every_row_of_the_runbook_table():
  rows = db.rows()
  assert len(rows) == 66
  assert rows[0][0] == 1 and rows[0][1] == "SPPR101" and "-Owner self -Turns 8" in rows[0][3]
  assert rows[-1][0] == 66 and rows[-1][1] == "SPIN107" and "-Owner foe -Turns 3" in rows[-1][3]


def test_the_blocked_rows_are_named_by_their_note():
  rows = {r[0]: r for r in db.rows()}
  assert "BLOCKED" in rows[26][4] and db.skipped(rows[26][4])
  assert "BLOCKED" in rows[31][4] and db.skipped(rows[31][4])
  assert "needs a foe caster" in rows[39][4] and db.skipped(rows[39][4])
  assert "do not run" in rows[57][4] and db.skipped(rows[57][4])
  assert not db.skipped(rows[1][4]) and not db.skipped(rows[53][4])


def test_a_bom_in_a_driver_output_is_not_printed_as_a_unicode_error():
  # PowerShell's Set-Content -Encoding utf8 writes a BOM; reading the last line as plain utf-8 left U+FEFF and the
  # Windows console (cp1252) died on row 62, so rows 63-66 never ran.
  src = open(os.path.join(ROOT, "tools", "duration_batch.py"), encoding="utf8").read()
  assert 'read_text(encoding="utf-8-sig")' in src
  assert 'reconfigure(errors="replace")' in src


def test_dry_run_prints_all_rows_and_marks_the_skips():
  p = subprocess.run(["python", "-I", os.path.join(ROOT, "tools", "duration_batch.py"), "--mode", "tb", "--dry-run"],
                     cwd=ROOT, capture_output=True, text=True, timeout=60)
  assert p.returncode == 0, p.stderr
  lines = p.stdout.splitlines()
  assert len(lines) == 66
  by = {int(x.split()[0]): x for x in lines}
  assert " SKIP " in by[26] and " SKIP " in by[31] and " SKIP " in by[39] and " SKIP " in by[57]
  assert " RUN " in by[1]
  assert "-Mode" not in by[1]
