# SPDX-License-Identifier: GPL-2.0-or-later
# Adds poster="assets/img/hero/<name>_poster.jpg" to every <video> in docs/index.html that
# lacks one, taken from its <source> file name. Idempotent.
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IDX = os.path.join(ROOT, "docs", "index.html")

src = open(IDX, encoding="utf-8").read()


def fix(m):
    tag, body = m.group(1), m.group(2)
    if "poster=" in tag:
        return m.group(0)
    s = re.search(r'<source src="assets/video/([^"]+)"', body)
    if not s:
        return m.group(0)
    name = s.group(1)[:-4]
    return '<video' + tag + f' poster="assets/img/hero/{name}_poster.jpg">' + body


src = re.sub(r"<video([^>]*)>(.*?</video>)", fix, src, flags=re.S)
open(IDX, "w", encoding="utf-8").write(src)
print("posters wired")
n = len(re.findall(r'<video[^>]*poster="assets/img/hero/([^"]+)"', src))
print("videos with poster:", n)
sys.exit(0)