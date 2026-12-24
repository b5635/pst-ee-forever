# SPDX-License-Identifier: GPL-2.0-or-later
"""Translations of PST Forever's own texts (core/text.h, docs/TRANSLATING.md).

  python -I tools/lang.py new LANG          start data/lang/LANG/strings.tra from the English list
  python -I tools/lang.py check LANG        what LANG lacks, has extra, or breaks ({0} placeholders, syntax)
  python -I tools/lang.py update LANG       rewrite LANG in the English order: its texts kept, new ones added in
                                            English under an "// untranslated" line, removed ones dropped
  python -I tools/lang.py aligned           all languages say what the English says now: record it (tools/lang_aligned.tsv).
                                            Refuses while a language lacks a text. tests/tools/test_lang.py fails on
                                            an English text that is new or changed since
  python -I tools/lang.py pseudo [--game DIR | --out DIR]
                                            a fake language (qps_PS: [Ŧëxŧ ŵïŧĥ àççëñŧš]) to see in game which texts
                                            go through the tables and that the fonts show accents

LANG is the game's language code (de_DE, fr_FR, ru_RU, ...). data/lang/en_US/strings.tra is written by
`pstf_tests --write-lang` from the code; do not edit it by hand.
"""
import argparse
import hashlib
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LANG_DIR = os.path.join(ROOT, "data", "lang")
KEY = re.compile(r"[A-Za-z0-9_.\-]+")
PLACEHOLDER = re.compile(r"\{\d\}")
# Keys whose text must stay as the game itself writes it (the mod reads these words in the game's own messages).
KEEP_IN_PSEUDO = ("engine.", "tbc.guard_match")

# Words matched against the game's own text, not shown: a translation adds one only when the game's word needs it.
OPTIONAL = ("tbc.guard_match", "engine.heal", "engine.casts")
ALIGNED = os.path.join(ROOT, "tools", "lang_aligned.tsv")


def parse_tra(text):
  """(entries {key: text}, order [keys], errors [(line, message)]) with the rules of core/text.cpp ParseTra."""
  entries, order, errors = {}, [], []
  i, line, n = 0, 1, len(text)
  if text.startswith("\ufeff"):
    i = 1

  def adv(k):
    nonlocal i, line
    seg = text[i:i + k]
    line += seg.count("\n")
    i += len(seg)

  def skip_line():
    end = text.find("\n", i)
    adv((end if end >= 0 else n) - i)

  def skip_space():
    while True:
      while i < n and text[i].isspace():
        adv(1)
      if text.startswith("//", i):
        skip_line()
      elif text.startswith("/*", i):
        end = text.find("*/", i + 2)
        if end < 0:
          errors.append((line, "unterminated /* comment"))
          adv(n - i)
        else:
          adv(end + 2 - i)
      else:
        return

  while True:
    skip_space()
    if i >= n:
      break
    at = line
    if text[i] != "@":
      errors.append((at, "expected @key"))
      skip_line()
      continue
    adv(1)
    m = KEY.match(text, i)
    key = m.group(0) if m else ""
    adv(len(key))
    if not key:
      errors.append((at, "empty key after @"))
      skip_line()
      continue
    skip_space()
    if i >= n or text[i] != "=":
      errors.append((at, "expected = after @" + key))
      skip_line()
      continue
    adv(1)
    skip_space()
    if text.startswith("~~~~~", i):
      close = "~~~~~"
    elif i < n and text[i] in "~\"":
      close = text[i]
    else:
      errors.append((at, "@%s: the text must start with ~ or \"" % key))
      skip_line()
      continue
    adv(len(close))
    end = text.find(close, i)
    if end < 0:
      errors.append((at, "@%s: the text has no closing %s" % (key, close)))
      break
    value = text[i:end].replace("\r", "")
    adv(end + len(close) - i)
    if key in entries:
      errors.append((at, "@%s appears twice (the later one counts)" % key))
    else:
      order.append(key)
    entries[key] = value
  return entries, order, errors


def tra_entry(key, value):
  q = "~~~~~" if "~" in value else "~"
  return "@%s = %s%s%s\n" % (key, q, value, q)


def read(path):
  with open(path, encoding="utf-8-sig", newline="") as f:
    return f.read()


def write(path, text):
  os.makedirs(os.path.dirname(path), exist_ok=True)
  with open(path, "w", encoding="utf-8", newline="\n") as f:
    f.write(text)


def lang_path(lang):
  if not re.fullmatch(r"[A-Za-z]{2,3}(_[A-Za-z]{2,4})?", lang):
    sys.exit("lang: %r is not a language code like de_DE" % lang)
  return os.path.join(LANG_DIR, lang, "strings.tra")


def english():
  e, order, errors = parse_tra(read(lang_path("en_US")))
  if errors:
    sys.exit("lang: data/lang/en_US/strings.tra has errors (run pstf_tests --write-lang): %s" % errors[:3])
  return e, order


def problems(lang):
  """(missing keys, extra keys, [(key, why)] broken, parse errors) of LANG against English."""
  en, order = english()
  tr, _, errors = parse_tra(read(lang_path(lang)))
  missing = [k for k in order if k not in tr and k not in OPTIONAL]
  extra = [k for k in tr if k not in en]
  broken = []
  for k, v in tr.items():
    if k in en and sorted(set(PLACEHOLDER.findall(v))) != sorted(set(PLACEHOLDER.findall(en[k]))):
      broken.append((k, "placeholders %s, English has %s" % (sorted(set(PLACEHOLDER.findall(v))),
                                                             sorted(set(PLACEHOLDER.findall(en[k]))))))
  return missing, extra, broken, errors


def languages():
  return sorted(d for d in os.listdir(LANG_DIR) if d != "en_US" and os.path.isdir(os.path.join(LANG_DIR, d)))


def fingerprint(text):
  return hashlib.sha256(text.encode("utf-8")).hexdigest()[:12]


def stale():
  """Keys whose English text is new or changed since the translations were last brought in line."""
  en, order = english()
  was = dict(ln.split("\t") for ln in read(ALIGNED).splitlines() if ln and not ln.startswith("#"))
  return [k for k in order if was.get(k) != fingerprint(en[k])]


def cmd_aligned(a):
  for l in languages():
    missing, extra, broken, errors = problems(l)
    if missing or extra or broken or errors:
      sys.exit("lang: %s is not complete yet (python -I tools/lang.py check %s)" % (l, l))
  en, order = english()
  changed = stale() if os.path.exists(ALIGNED) else order
  write(ALIGNED, "# English texts all translations are in line with (python -I tools/lang.py aligned)\n" +
        "".join("%s\t%s\n" % (k, fingerprint(en[k])) for k in order))
  print("lang: %d texts recorded as in line in every language: %s" % (len(changed), " ".join(changed[:20])))


def cmd_new(a):
  dst = lang_path(a.lang)
  if os.path.exists(dst):
    sys.exit("lang: %s exists already (use update)" % os.path.relpath(dst, ROOT))
  text = read(lang_path("en_US"))
  head = ("// PST Forever in %s. Started from the English list; translate the texts between the tildes.\n"
          "// python -I tools/lang.py check %s  shows what is left; docs/TRANSLATING.md has the rules.\n" % (a.lang, a.lang))
  body = text.split("\n\n", 1)[1] if "\n\n" in text else text
  write(dst, head + "\n" + body)
  print("lang: wrote %s" % os.path.relpath(dst, ROOT))


def cmd_check(a):
  missing, extra, broken, errors = problems(a.lang)
  en, _ = english()
  for line, why in errors:
    print("error: line %d: %s" % (line, why))
  for k, why in broken:
    print("broken: @%s: %s (the game shows the English text instead)" % (k, why))
  for k in extra:
    print("extra: @%s is no text of this build (ignored)" % k)
  for k in missing[:a.show]:
    print("missing: @%s = ~%s~" % (k, en[k][:70].replace("\n", " ")))
  if len(missing) > a.show:
    print("missing: ... and %d more" % (len(missing) - a.show))
  tr = parse_tra(read(lang_path(a.lang)))[0]
  done = len([k for k in en if k in tr and tr[k] != en[k]])
  print("lang: %s: %d of %d texts differ from the English (%d%%), %d missing, %d broken, %d extra, %d syntax errors" %
        (a.lang, done, len(en), 100 * done // max(1, len(en)), len(missing), len(broken), len(extra), len(errors)))
  return 1 if errors or broken else 0


def cmd_update(a):
  en, order = english()
  path = lang_path(a.lang)
  text = read(path)
  tr, _, errors = parse_tra(text)
  if errors:
    sys.exit("lang: fix these first: %s" % errors[:5])
  head = []
  for ln in text.splitlines():
    if not ln.startswith("//"):
      break
    head.append(ln)
  out = "\n".join(head) + "\n" if head else ""
  group = None
  added = 0
  for k in order:
    top = k.split(".", 1)[0]
    if top != group:
      group = top
      out += "\n// ---- %s\n" % top
    if k in tr:
      out += tra_entry(k, tr[k])
    elif k not in OPTIONAL:
      out += "// untranslated\n" + tra_entry(k, en[k])
      added += 1
  write(path, out)
  dropped = len([k for k in tr if k not in en])
  print("lang: %s: %d new texts added in English, %d old ones dropped" % (a.lang, added, dropped))


ACCENT = str.maketrans("AaCcEeIiNnOoSsTtUuYyZzWwHh", "ÀàÇçËëÏïÑñÖöŠšŦŧÜüÝýŽžŴŵĤĥ")


def pseudo_text(s):
  """Accented, a third longer, in brackets; {0} placeholders, "- " / "# " line starts and ^-codes kept."""
  out_lines = []
  for ln in s.split("\n"):
    lead = ""
    m = re.match(r"(\s*(?:- |# )?)", ln)
    if m:
      lead, ln = m.group(1), ln[len(m.group(1)):]
    parts = re.split(r"(\{\d\}|\^0x[0-9a-fA-F]{8}|\^[-$])", ln)
    body = "".join(p if re.fullmatch(r"\{\d\}|\^0x[0-9a-fA-F]{8}|\^[-$]", p) else p.translate(ACCENT) for p in parts)
    pad = "·" * (len(ln) // 3)
    out_lines.append(lead + ("[" + body + pad + "]" if ln.strip() else body))
  return "\n".join(out_lines)


def cmd_pseudo(a):
  en, order = english()
  out = "// PST Forever pseudo-language qps_PS (tools/lang.py pseudo): every text that goes through the tables\n" \
        "// shows [Àççëñŧëð·····]; one in plain English did not.\n"
  for k in order:
    out += tra_entry(k, en[k] if k.startswith(KEEP_IN_PSEUDO) else pseudo_text(en[k]))
  if a.game:
    dst = os.path.join(a.game, "pst_forever", "lang", "qps_PS", "strings.tra")
  else:
    dst = os.path.join(a.out or os.path.join(ROOT, "build", "lang"), "qps_PS", "strings.tra")
  write(dst, out)
  print("lang: wrote %s (%d texts). Set [text] language=qps_PS in pst_forever.ini to see it." % (dst, len(order)))


def main():
  p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  sub = p.add_subparsers(dest="cmd", required=True)
  s = sub.add_parser("new"); s.add_argument("lang"); s.set_defaults(fn=cmd_new)
  s = sub.add_parser("check"); s.add_argument("lang"); s.add_argument("--show", type=int, default=20)
  s.set_defaults(fn=cmd_check)
  s = sub.add_parser("update"); s.add_argument("lang"); s.set_defaults(fn=cmd_update)
  s = sub.add_parser("aligned"); s.set_defaults(fn=cmd_aligned)
  s = sub.add_parser("pseudo"); s.add_argument("--game"); s.add_argument("--out"); s.set_defaults(fn=cmd_pseudo)
  a = p.parse_args()
  sys.exit(a.fn(a) or 0)


if __name__ == "__main__":
  main()
