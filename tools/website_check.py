# SPDX-License-Identifier: GPL-2.0-or-later
# Quick website QA: every local src/href/poster in docs/index.html must exist on disk.
import os
import re
import sys

base = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "docs")
src = open(os.path.join(base, "index.html"), encoding="utf-8").read()
refs = set(re.findall(r'(?:src|href|poster)="([^"]+)"', src))
missing = []
count = 0
for r in sorted(refs):
    if r.startswith(("http", "mailto", "#", "data:")):
        continue
    r2 = r.split("#")[0].split("?")[0]
    if not r2:
        continue
    count += 1
    if not os.path.exists(os.path.join(base, r2)):
        missing.append(r)
if missing:
    print("MISSING:")
    for m in missing:
        print("  ", m)
else:
    print("all local refs ok")
print("local refs checked:", count)
sys.exit(1 if missing else 0)