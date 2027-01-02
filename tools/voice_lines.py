# SPDX-License-Identifier: GPL-2.0-or-later
"""The texts Planescape Torment Forever can read aloud, and a voice pack made from your recordings (docs/VOICING.md).

  python -I tools/voice_lines.py list OUT.tsv      every text: kind, speaker, number, file name, title, words to say
  python -I tools/voice_lines.py check [DIR]       how much is voiced, in the game or in a folder of VT*.WAV files
  python -I tools/voice_lines.py pack DIR OUT      recordings named by number (39735.wav) -> a WeiDU mod in OUT

  --kinds quest,journal,bestiary,item,spell,biography,examine     only these (default: all)
  --missing          list: only the texts with no voice yet
  --name NAME        pack: the mod's folder name (default MyVoices)
  --game DIR         the game folder            --lang en_US    which dialog.tlk

It only reads the game; `pack` writes to OUT. A text is known by its number in dialog.tlk (the "strref"). The screens
play override/VT<number>.WAV; examine texts play the sound that dialog.tlk names for them, so the pack sets that too.
"""
import argparse, csv, importlib.util, os, re, shutil, struct, subprocess, sys
from collections import Counter, namedtuple
from concurrent.futures import ThreadPoolExecutor

_spec = importlib.util.spec_from_file_location("ieres", os.path.join(os.path.dirname(os.path.abspath(__file__)), "ieres.py"))
ieres = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ieres)

KINDS = ("quest", "journal", "bestiary", "item", "spell", "biography", "examine")
NARRATOR, HERO = "Narrator", "Nameless One"
# CPlanescape::GetBiography (lin 59EFD0): one fixed text per party member
BIOGRAPHIES = {38787: HERO, 39423: "Morte", 39424: "Annah", 39425: "Dak'kon", 39426: "Fall-From-Grace",
               39427: "Ignus", 39428: "Nordom", 39429: "Vhailor"}
COLUMNS = ("kind", "speaker", "strref", "file", "voiced", "title", "say", "full_text")
NONE = 0xFFFFFFFF
Line = namedtuple("Line", "kind speaker ref title")


class Tlk:
  """dialog.tlk: text and sound name of each number. The Enhanced Edition stores UTF-8."""

  def __init__(s, data):
    s.d = data
    s.n, s.base = struct.unpack_from("<II", data, 10)

  def text(s, ref):
    if not 0 <= ref < s.n: return ""
    off, ln = struct.unpack_from("<II", s.d, 18 + ref * 26 + 18)
    return s.d[s.base + off:s.base + off + ln].decode("utf-8", "replace").rstrip("\0")

  def sound(s, ref):
    if not 0 <= ref < s.n: return ""
    flags = struct.unpack_from("<H", s.d, 18 + ref * 26)[0]
    return s.d[18 + ref * 26 + 2:18 + ref * 26 + 10].split(b"\0")[0].decode("latin1").upper() if flags & 2 else ""


# ---- where the texts are (pure: bytes or text in, numbers out)

def _code(lua):
  return re.sub(r"--[^\n]*", "", lua)


def quest_refs(lua):
  """BGEE.LUA createEntry(quest, entry, ..) -> [(entry, quest)]"""
  return [(int(e), int(q)) for q, e in re.findall(r"\bcreateEntry\s*\(\s*(\d+)\s*,\s*(\d+)", _code(lua))]


def bestiary_refs(lua):
  """BGEE.LUA's bestiary table -> [(text, name)]; desc0, desc1, .. are the versions a creature's entry goes through."""
  m = re.search(r"^bestiary\s*=\s*\{(.*?)^\}", _code(lua), re.S | re.M)
  out = []
  for entry in re.findall(r"\{([^{}]*)\}", m.group(1) if m else ""):
    name = re.search(r"\bname\s*=\s*(\d+)", entry)
    out += [(int(r), int(name.group(1)) if name else -1) for r in re.findall(r"\bdesc\d+\s*=\s*(\d+)", entry)]
  return out


def dlg_journal_refs(d):
  """A dialogue's journal entries: the replies with flag 0x10, and AddJournalEntry in its actions."""
  if d[:8] != b"DLG V1.0": return []
  nt, ot = struct.unpack_from("<II", d, 0x10)
  refs = [struct.unpack_from("<I", d, ot + i * 32 + 8)[0] for i in range(nt)
          if struct.unpack_from("<I", d, ot + i * 32)[0] & 0x10]
  ao, ac = struct.unpack_from("<II", d, 0x28)
  for i in range(ac):
    o, ln = struct.unpack_from("<II", d, ao + i * 8)
    refs += [int(x) for x in re.findall(rb"AddJournalEntry\s*\(\s*(\d+)", d[o:o + ln], re.I)]
  return [r for r in refs if r != NONE]


def bcs_journal_refs(b, action):
  """AddJournalEntry in a compiled script: AC <id> + three objects + the first number."""
  obj = rb"OB[^B]*?OB\s*"
  return [int(x) for x in re.findall(rb"AC\s*%d\s*%s(\d+)" % (action, obj * 3), b)]


def info_refs(d):
  """An area's examine texts: the trigger regions of type 1 (info point), their text at +0x64."""
  if d[:4] != b"AREA": return []
  n, off = struct.unpack_from("<HI", d, 0x5A)
  rows = [(struct.unpack_from("<H", d, off + i * 0xC4 + 0x20)[0], struct.unpack_from("<I", d, off + i * 0xC4 + 0x64)[0])
          for i in range(n)]
  return [ref for kind, ref in rows if kind == 1 and ref != NONE]


def spoken(text, kind):
  """A first guess at the words to read: no colour codes, for items and spells no title, numbers or notes, and no
  "[Annah Bio]" in front of a biography."""
  text = re.sub(r"\^N.*?\^-", "", text.replace("\r", ""), flags=re.S)
  text = re.sub(r"\^(0x[0-9A-Fa-f]{8}|.)", "", text)
  if kind == "biography": text = re.sub(r"^\s*\[[^\]]*\]", "", text)
  paras = [p.strip() for p in re.split(r"\n\s*\n", text) if p.strip()]
  if kind in ("item", "spell"):
    stat = re.compile(r"^\s*([^\W\d_a-z][\w' /()-]{1,40}:|[-+]?\d|(Not )?[Uu]sable |NOTE)")
    # Korean and Chinese have no capitals: isupper() is False for their letters, so their sentences are not taken for titles
    title = lambda ln: all(c.isupper() for c in ln if c.isalpha())
    kept = ["\n".join(ln for ln in p.split("\n") if not stat.match(ln) and not title(ln)).strip() for p in paras]
    paras = [p for p in kept if p and (len(p) > 60 or p[-1] in ".!?\"'")]
  return "\n\n".join(paras)


# ---- reading the game

def names(ext):
  ieres._key = ieres._key or ieres.load_key()
  over = os.listdir(os.path.join(ieres.GAME, "override"))
  return sorted({n for n, t in ieres._key if t == ext} | {f[:-4].upper() for f in over if f.upper().endswith("." + ext)})


def collect(kinds, tlk):
  """[Line], each (kind, number) once, texts that are empty left out."""
  found = []
  add = lambda kind, who, ref, title=-1: found.append(Line(kind, who, ref, title))
  if {"quest", "bestiary"} & set(kinds):
    lua = ieres.read("BGEE", "LUA").decode("utf-8", "replace")
    for ref, quest in quest_refs(lua): add("quest", HERO, ref, quest)
    for ref, name in bestiary_refs(lua): add("bestiary", NARRATOR, ref, name)
  if "journal" in kinds:
    ids = ieres.read("ACTION", "IDS").decode("latin1")
    action = int(re.search(r"^\s*(\w+)\s+AddJournalEntry\(", ids, re.M | re.I).group(1), 0)
    for ext, get in (("DLG", dlg_journal_refs), ("BCS", lambda b: bcs_journal_refs(b, action))):
      for n in names(ext):
        for ref in get(ieres.read(n, ext) or b""): add("journal", HERO, ref)
  for ext, kind, name_at, desc_at in (("ITM", "item", 0x08, (0x50, 0x54)), ("SPL", "spell", 0x08, (0x50,))):
    if kind not in kinds: continue
    for n in names(ext):
      d = ieres.read(n, ext) or b""
      if len(d) < 0x72: continue
      u32 = lambda o: struct.unpack_from("<I", d, o)[0]
      for at in desc_at:
        # an item has two names and two descriptions: unidentified, identified
        add(kind, NARRATOR, u32(at), u32(0x0C) if at == 0x54 and u32(0x0C) != NONE else u32(name_at))
  for ref, who in BIOGRAPHIES.items(): add("biography", who, ref)
  if "examine" in kinds:
    for n in names("ARE"):
      for ref in info_refs(ieres.read(n, "ARE") or b""): add("examine", NARRATOR, ref)
  seen, out = set(), []
  for ln in found:
    # number 0 is the game's "<NO TEXT>"
    if ln.ref and ln.kind in kinds and (ln.kind, ln.ref) not in seen and tlk.text(ln.ref).strip():
      seen.add((ln.kind, ln.ref))
      out.append(ln)
  return sorted(out, key=lambda x: (KINDS.index(x.kind), x.ref))


def wavs(folder):
  return {f[:-4].upper() for f in os.listdir(folder) if f.upper().endswith(".WAV")}


def voice_file(line, tlk):
  """The sound (no extension) this text plays, "" when an examine text has none set."""
  return tlk.sound(line.ref) if line.kind == "examine" else "VT%d" % line.ref


# ---- commands

def cmd_list(a, tlk):
  have = wavs(os.path.join(ieres.GAME, "override"))
  rows = []
  for ln in collect(a.kinds, tlk):
    name = voice_file(ln, tlk)
    voiced = name in have
    if a.missing and voiced: continue
    full = tlk.text(ln.ref).replace("\r", "")
    rows.append((ln.kind, ln.speaker, ln.ref, (name or "EX%d" % ln.ref) + ".WAV", "yes" if voiced else "no",
                 tlk.text(ln.title).strip(), spoken(full, ln.kind), full))
  with open(a.paths[0], "w", encoding="utf-8-sig", newline="") as f:
    w = csv.writer(f, delimiter="\t")
    w.writerow(COLUMNS)
    w.writerows(rows)
  print("%s: %d texts (%s)" % (a.paths[0], len(rows), ", ".join("%s %d" % x for x in Counter(r[0] for r in rows).items())))


def cmd_check(a, tlk):
  folder = a.paths[0] if a.paths else os.path.join(ieres.GAME, "override")
  have, lines = wavs(folder), collect(a.kinds, tlk)
  for kind in a.kinds:
    of = [ln for ln in lines if ln.kind == kind]
    done = sum(voice_file(ln, tlk) in have for ln in of)
    print("%-10s %5d of %5d voiced" % (kind, done, len(of)))
  if set(a.kinds) == set(KINDS):
    used = {"VT%d" % ln.ref for ln in lines if ln.kind != "examine"}
    extra = sorted(n for n in have if re.fullmatch(r"VT\d+", n) and n not in used)
    print("%d VT files belong to no text in this list%s" % (len(extra), ": " + " ".join(extra[:10]) if extra else ""))


TP2 = """BACKUP ~{name}/backup~
AUTHOR ~you~
VERSION ~1.0~

BEGIN ~{name}: voices for Planescape Torment Forever~
COPY ~{name}/audio~ ~override~
"""


def tra_entry(ref, text, sound):
  return "@%d = ~~~~~%s~~~~~ [%s]\n" % (ref, text, sound)


def cmd_pack(a, tlk):
  src, out = a.paths
  if not re.fullmatch(r"\w+", a.name): sys.exit("--name: letters, digits and _ only")
  ffmpeg = shutil.which("ffmpeg") or sys.exit("pack needs ffmpeg (https://ffmpeg.org) on the PATH")
  recs = {}
  for f in sorted(os.listdir(src)):
    m = re.fullmatch(r"(?:VT|EX)?(\d+)\.(wav|ogg|flac|mp3|m4a|opus)", f, re.I)
    if not m:
      print("left out, its name is not a text number:", f)
      continue
    ref = int(m.group(1))
    if ref in recs: sys.exit("two recordings for text %d: %s and %s" % (ref, recs[ref], f))
    recs[ref] = f
  uses = {}
  for ln in collect(KINDS, tlk): uses.setdefault(ln.ref, set()).add(ln.kind)
  for ref in [r for r in recs if r not in uses]: print("left out, the game never shows this text:", recs.pop(ref))
  if not recs: sys.exit("no recordings to pack in " + src)
  mod = os.path.join(out, a.name)
  if os.path.exists(mod): sys.exit(mod + " is there already; delete it or pick another --name")
  audio = os.path.join(mod, "audio")
  os.makedirs(audio)
  jobs, examine = [], []
  for ref, f in recs.items():
    if uses[ref] - {"examine"}: jobs.append((f, "VT%d" % ref))
    if "examine" in uses[ref]:
      jobs.append((f, "EX%d" % ref))
      examine.append(ref)

  def convert(job):
    # Ogg Vorbis, mono, 22050 Hz, named .WAV: the engine looks at the contents
    return job[0], subprocess.run([ffmpeg, "-v", "error", "-y", "-i", os.path.join(src, job[0]), "-map", "0:a:0", "-map_metadata", "-1",
                                   "-ac", "1", "-ar", "22050", "-c:a", "libvorbis", "-q:a", "5", "-f", "ogg",
                                   os.path.join(audio, job[1] + ".WAV")], capture_output=True, text=True, stdin=subprocess.DEVNULL)

  with ThreadPoolExecutor(min(8, os.cpu_count() or 1)) as pool:
    bad = [(f, r.stderr.strip()) for f, r in pool.map(convert, jobs) if r.returncode]
  if bad: sys.exit("ffmpeg could not read:\n" + "\n".join("  %s: %s" % b for b in bad))
  tp2 = TP2.format(name=a.name)
  if examine:
    # STRING_SET writes the text and the sound of a dialog.tlk entry: the text is the one it has now
    with open(os.path.join(mod, "examine.tra"), "w", encoding="utf-8", newline="\n") as f:
      for ref in sorted(examine): f.write(tra_entry(ref, tlk.text(ref), "EX%d" % ref))
    tp2 += "LOAD_TRA ~%s/examine.tra~\n" % a.name + "".join("STRING_SET %d @%d\n" % (r, r) for r in sorted(examine))
  with open(os.path.join(out, "setup-%s.tp2" % a.name), "w", encoding="utf-8", newline="\n") as f: f.write(tp2)
  print("%s: %d sound files, %d examine texts" % (mod, len(jobs), len(examine)))


def main(argv):
  p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  p.add_argument("command", choices=("list", "check", "pack"))
  p.add_argument("paths", nargs="*")
  p.add_argument("--kinds", default=",".join(KINDS))
  p.add_argument("--missing", action="store_true")
  p.add_argument("--name", default="MyVoices")
  p.add_argument("--game", default=ieres.GAME)
  p.add_argument("--lang", default="en_US")
  a = p.parse_args(argv)
  if len(a.paths) not in {"list": (1,), "check": (0, 1), "pack": (2,)}[a.command]: p.error("wrong number of paths for " + a.command)
  a.kinds = [k for k in KINDS if k in a.kinds.split(",")] if set(a.kinds.split(",")) <= set(KINDS) else p.error("--kinds: " + ",".join(KINDS))
  if not os.path.exists(os.path.join(a.game, "chitin.key")): p.error("no chitin.key in %s: give the game folder with --game" % a.game)
  ieres.GAME = a.game
  with open(os.path.join(a.game, "lang", a.lang, "dialog.tlk"), "rb") as f: tlk = Tlk(f.read())
  {"list": cmd_list, "check": cmd_check, "pack": cmd_pack}[a.command](a, tlk)


if __name__ == "__main__":
  main(sys.argv[1:])
