# SPDX-License-Identifier: GPL-2.0-or-later
# Website checks for docs/*.html, no browser needed (tests/tools/test_website.py runs them too):
#   python -I tools/website_check.py
# Every local link, anchor and file exists, no file under docs/assets is unused, pictures and videos carry
# their size (no jumping layout), every player has a poster, link previews use full URLs, ids are unique,
# and each page is in every page's menu. A page that only sends old links on to their new place (http-equiv="refresh")
# needs working targets and no more. Looks at the pages in a browser: tools/website_qa.py.
import os
import re
import sys

DOCS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "docs")
SITE = "https://b5635.github.io/pst-ee-forever/"


def check(docs=DOCS):
    pages = sorted(f for f in os.listdir(docs) if f.endswith(".html"))
    text = {p: open(os.path.join(docs, p), encoding="utf-8").read() for p in pages}
    ids = {p: re.findall(r'\bid="([^"]+)"', t) for p, t in text.items()}
    bad, used = [], set()
    moved = {p for p, t in text.items() if 'http-equiv="refresh"' in t}
    for p in sorted(moved):  # the targets stand in its script: "old anchor": "page.html#anchor"
        for r in sorted(set(re.findall(r'"([\w-]+\.html(?:#[\w-]+)?)"', text[p]))):
            path, _, anchor = r.partition("#")
            if path not in text or path in moved or (anchor and anchor not in ids[path]):
                bad.append(f"{p}: sends to {r}, which does not exist")
    for css in re.findall(r'url\("\.\./([^"]+)"\)', open(os.path.join(docs, "assets", "css", "site.css"), encoding="utf-8").read()):
        used.add(f"assets/{css}")
        if not os.path.exists(os.path.join(docs, "assets", css)):
            bad.append(f"site.css: missing file {css}")
    pages = [p for p in pages if p not in moved]
    for p in pages:
        t = text[p]
        bad += [f"{p}: id {i} is there twice" for i in set(ids[p]) if ids[p].count(i) > 1]
        for r in sorted(set(re.findall(r'(?:src|href|poster|data-modal)="([^"]+)"', t))):
            if r.startswith(("http", "mailto:", "data:")):
                continue
            path, _, anchor = r.partition("#")
            if path and not os.path.exists(os.path.join(docs, path)):
                bad.append(f"{p}: missing file {r}")
            elif anchor and anchor not in ids.get(path or p, ()):
                bad.append(f"{p}: missing anchor {r}")
            used.add(path)
        for tag in re.findall(r"<(?:img|video)\b[^>]*>", t):
            hosted = "i.ytimg.com" in tag
            if not hosted and "controls" not in tag and "aria-hidden" not in tag and \
                    not re.search(r'width="\d+" height="\d+"', tag):
                bad.append(f"{p}: no size on {tag[:90]}")
            if tag.startswith("<video") and "controls" not in tag and "poster=" not in tag:
                bad.append(f"{p}: no poster on {tag[:90]}")
            if tag.startswith("<img") and not re.search(r'alt="[^"]', tag):
                bad.append(f"{p}: no alt text on {tag[:90]}")
        og = re.search(r'property="og:image" content="([^"]+)"', t)
        if not og or not og.group(1).startswith(SITE):
            bad.append(f"{p}: og:image must be a full URL")
        else:
            used.add(og.group(1)[len(SITE):])
        menu = t[t.index("<nav"):t.index("</nav>")]
        bad += [f"{p}: {q} is not in the menu" for q in pages if q != "index.html" and f'href="{q}"' not in menu]
        bad += [f"{p}: {q} is in the menu twice" for q in pages if menu.count(f'href="{q}"') > 1]
    for root, _dirs, files in os.walk(os.path.join(docs, "assets")):
        for f in files:
            rel = os.path.relpath(os.path.join(root, f), docs).replace("\\", "/")
            if rel not in used and f != "LICENSES.txt":
                bad.append(f"no page uses {rel}")
    return bad


if __name__ == "__main__":
    problems = check()
    print("\n".join(problems) or "website ok")
    sys.exit(1 if problems else 0)
