# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/voice_lines.py (docs/VOICING.md): which texts the mod can read, found in made-up files and in the installed game."""
import importlib.util
import os
import struct

import needs

ROOT = needs.ROOT
_spec = importlib.util.spec_from_file_location("voice_lines", os.path.join(ROOT, "tools", "voice_lines.py"))
v = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(v)

LUA = """
	createQuest    ( 37696 ) --Find "Pharod."
	createEntry    ( 37696, 39732, {} ) --Find "Pharod.", assigned
	--createEntry    ( 1, 2, {} )
bestiary =
{
	{
		 name=3594,
		 desc0=3595,
	},
	{
		 index=5, name=10, global='X',
		 desc0=11, desc1=12,
	},
}
other = { { desc0=99 } }
"""


def tlk(rows):
  """rows: [(text, sound)]"""
  head, body = b"", b""
  for text, sound in rows:
    raw = text.encode("utf-8")
    head += struct.pack("<H8sIIII", 3 if sound else 1, sound.encode(), 0, 0, len(body), len(raw))
    body += raw
  return v.Tlk(b"TLK V1  " + struct.pack("<HII", 0, len(rows), 18 + len(head)) + head + body)


def test_lua_tables():
  assert v.quest_refs(LUA) == [(39732, 37696)]
  assert v.bestiary_refs(LUA) == [(3595, 3594), (11, 10), (12, 10)]


def test_dialogue_journal_entries():
  replies = struct.pack("<IiiII8sI", 0x10, -1, 700, 0, 0, b"", 0) + struct.pack("<IiiII8sI", 0x1, 5, 701, 0, 0, b"", 0)
  act = b"AddJournalEntry(702,INFO)"
  at = 0x34 + len(replies)
  head = b"DLG V1.0" + struct.pack("<11I", 0, 0x34, 2, 0x34, 0, 0, 0, 0, at, 1, 0)
  assert v.dlg_journal_refs(head + replies + struct.pack("<II", at + 8, len(act)) + act) == [700, 702]


def test_script_journal_entries():
  ob = b"OB\n0 0 0 0 0 0 0 0 0 0 0 0 \"\"OB\n"
  bcs = b"AC\n9" + ob * 3 + b"703 0 0 0 0\"\" \"\" AC\nAC\n10" + ob * 3 + b"704 0 0 0 0\"\" \"\" AC\n"
  assert v.bcs_journal_refs(bcs, 9) == [703]


def test_area_info_points():
  def region(kind, ref):
    r = bytearray(0xC4)
    struct.pack_into("<H", r, 0x20, kind)
    struct.pack_into("<I", r, 0x64, ref)
    return bytes(r)
  head = bytearray(0x60)
  head[:8] = b"AREAV1.0"
  struct.pack_into("<HI", head, 0x5A, 3, 0x60)
  assert v.info_refs(bytes(head) + region(1, 800) + region(0, 801) + region(1, v.NONE)) == [800]


def test_words_to_say():
  item = "CHARCOAL CHARM\nSpecial:\n   +50% Resistance to Fire\nWeight: 0\n\nA charred bone.\n\n^NNOTE: Do not eat.^-"
  assert v.spoken(item, "item") == "A charred bone."
  assert v.spoken("I met a man.\r\n\r\n^NNOTE: 5 xp^-", "journal") == "I met a man."


def test_words_to_say_without_latin_letters():
  # a name, "Weight: 0", "Not usable by Mages", then a sentence with HP in it
  korean = "검은 씨앗\n중량: 0\n메이지는 사용 불가\n\n이 씨앗은 HP를 2 포인트 회복시킨다."
  assert v.spoken(korean, "item") == "이 씨앗은 HP를 2 포인트 회복시킨다."
  assert v.spoken("ЧЁРНОЕ СЕМЯ\nВес: 0\n\nМаленькое чёрное семя.", "item") == "Маленькое чёрное семя."
  assert v.spoken("POŽEHNÁNÍ\nÚroveň: 1\n\nDar společníkům.", "spell") == "Dar společníkům."


def test_biography_has_no_tag():
  assert v.spoken("[Annah Bio]Aye, now what?", "biography") == "Aye, now what?"
  assert v.spoken("Of course you got questions.", "biography") == "Of course you got questions."


def test_tlk_and_file_names():
  t = tlk([("", ""), ("Füße", "VV1"), ("quiet", "")])
  assert (t.text(1), t.sound(1), t.sound(2), t.text(9)) == ("Füße", "VV1", "", "")
  line = lambda kind, ref: v.Line(kind, "", ref, -1)
  assert v.voice_file(line("item", 1), t) == "VT1"
  assert v.voice_file(line("examine", 1), t) == "VV1"
  assert v.tra_entry(5, "a ~b~ c", "EX5") == "@5 = ~~~~~a ~b~ c~~~~~ [EX5]\n"


@needs.game
def test_installed_game():
  """Every VT file of an installed voice pack belongs to a text in the list (PST Revoiced: 2123 files, none left over)."""
  with open(os.path.join(needs.GAME, "lang", "en_US", "dialog.tlk"), "rb") as f: t = v.Tlk(f.read())
  lines = v.collect(v.KINDS, t)
  have = {(ln.kind, ln.ref) for ln in lines}
  assert {("quest", 39735), ("bestiary", 3595), ("biography", 38787), ("item", 23927), ("spell", 51300), ("examine", 5182)} <= have
  files = {n for n in v.wavs(os.path.join(needs.GAME, "override")) if n[:2] == "VT" and n[2:].isdigit()}
  assert not files - {"VT%d" % ln.ref for ln in lines}
