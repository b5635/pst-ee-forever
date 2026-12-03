# SPDX-License-Identifier: GPL-2.0-or-later
"""Our struct offsets and engine addresses against the EEex port for our exact Torment.exe (tools/eeex_audit.py).
A second, independent source: a new kOff*/kRva* that contradicts it, or that nobody compared yet, fails here.
Skipped without the EEex folder (git-ignored; env PSTF_EEEX or resources/EEex-Torment-main)."""
import importlib.util, os
import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
_spec = importlib.util.spec_from_file_location("eeex_audit", os.path.join(ROOT, "tools", "eeex_audit.py"))
ea = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ea)
pytestmark = pytest.mark.skipif(not os.path.isdir(ea.EEEX), reason="no EEex folder")

# sizes EEex asserts for Torment (its header checks and PLAN.md)
SIZES = {"CGameSprite": 0x52C8, "CGameEffect": 0x160, "CAIAction": 0x80, "uiMenu": 0x98, "CInfGame": 0xD140,
         "CBaldurChitin": 0x1910, "CGameArea": 0x1180, "CInfinity": 0x460, "CScreenWorld": 0xCA8}


@pytest.fixture(scope="module")
def hdr():
    return ea.load_header()


def test_layout_calculator(hdr):
    layout, badpad, unparsed = hdr
    assert {k: layout(k)[0] for k in SIZES} == SIZES
    for st in set(ea.PREFIX.values()): layout(st)
    # every _ptpad_<hex> in those structs sits at the offset its name says
    assert badpad == {}
    assert unparsed == []


def test_every_offset_was_compared(hdr):
    accepted, rows = ea.accepted_offsets(), ea.offset_rows(hdr)
    assert len(rows) > 190
    bad = [(n, hex(v), f) for n, v, f in rows if accepted.get(n) != (v, f)]
    assert bad == [], "check the field, then: python -I tools/eeex_audit.py offsets --write"


def test_shared_addresses():
    accepted, rows = ea.accepted_offsets(), ea.shared_addrs()
    assert len(rows) >= 51
    bad = [(n, hex(va), ls) for n, va, ls in rows if accepted.get(n) != (va, "label: " + ls[-1])]
    assert bad == [], "check both names, then: python -I tools/eeex_audit.py offsets --write"


def test_names_of_one_function_agree():
    # EEex merges identical functions; the rest of the rules of same_name
    assert ea.same_name("CString::Construct(char*)", "CString::CString(char const*)")
    assert ea.same_name("CString::Destruct", "CString::~CString()")
    assert not ea.same_name("CString::Destruct", "CString::CString()")
    assert not ea.same_name("CAIAction::operator=", "CAIAction::CAIAction(void)")


# EEex labels that are wrong or name no function (docs/EEEX_PLAN.md phase 5)
LABEL_OK = {0x1403DA700, 0x14042BBD1, 0x140580078}


def test_labels_match_our_names():
    rows = ea.name_rows()
    assert len(rows) >= 345
    bad = [(st, hex(va), theirs, ours) for st, va, theirs, ours in rows if st != "agree" and va not in LABEL_OK]
    assert bad == [], "read it on both sides (re.py code), then resources/re/win/manual_names.tsv and FROM=match re_pipeline.sh"
