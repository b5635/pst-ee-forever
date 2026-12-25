# SPDX-License-Identifier: GPL-2.0-or-later
"""Codegen guard for the built DLL (python -m pytest tests/tools -q).

An instruction whose memory operand is the absolute address 0 is never a feature of ours: MSVC folds a
write to a fixed engine address into an SSE store (MOVD), and MOVD has no 64-bit absolute displacement,
so the emitted disp32 is 0 and every write lands at address 0. That is the 0.1.9 crash: four stores at
pst_forever.dll+0x95343, inside engine::RenderTextureDetour, putting the scratch-surface region back
after a batch flush (src/engine/gl_world.cpp WriteScratch, whose base now comes from the engine's own
lea at install, so the address stays in a register). The VS2022-family compiler vectorises this fold;
the VS2019 build we develop with does not, so CI could ship a DLL that crashes while check.ps1 passes.

The one deliberate null write is pstf::InjectedFault (src/core/crashlog.cpp): the PSTF_FAULT probe
stores the immediate 1 to address 0 to exercise the crash handler.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from dll_off import abs_zero_ops, sections  # noqa: E402

# Every built DLL we ship or test: the VS2019 default build and, when configured, a VS2022 build.
DLLS = ["build/Release/pst_forever.dll", "build/vs2022/Release/pst_forever.dll"]
# tools\check.ps1 -Build DIR (and CI) name their own build folder's DLL here.
if os.environ.get("PSTF_DLL"):
    DLLS.append(os.environ["PSTF_DLL"])

INJECTED_FAULT = "c70425000000"  # mov dword ptr [0], 1 (crashlog.cpp InjectedFault)


def text_slice(dll):
    _, secs = sections(dll)
    name, srva, _vsize, rawoff, rawsize = next(s for s in secs if s[0] == ".text")
    return open(dll, "rb").read()[rawoff:rawoff + rawsize], srva


def test_scanner_tells_absolute_from_rip_relative():
    pad = b"\x90" * 8
    # The 0.1.9 crash bytes: movd dword ptr [0], xmm6 (SIB, no base, no index).
    assert [h[1] for h in abs_zero_ops(pad + bytes.fromhex("660f7e342500000000") + pad, 0)] == ["660f7e342500"]
    # The probe: mov dword ptr [0], 1.
    assert [h[1] for h in abs_zero_ops(pad + bytes.fromhex("c7042500000000" "01000000") + pad, 0)] == [INJECTED_FAULT]
    # mov edx, [rip+0] (CI v0.1.11, RVA B76DA) and movd xmm0, [rip+0]: the next instruction, not address 0.
    assert abs_zero_ops(pad + bytes.fromhex("8b1500000000") + pad, 0) == []
    assert abs_zero_ops(pad + bytes.fromhex("660f6e0500000000") + pad, 0) == []


def test_built_dll_has_no_folded_absolute_zero_operand():
    import pytest
    built = [os.path.join(ROOT, p) for p in DLLS if os.path.exists(os.path.join(ROOT, p))]
    if not built:
        pytest.skip("no built DLL: run tools\\check.ps1 first")
    for dll in built:
        hits = abs_zero_ops(*text_slice(dll))
        # The fault probe must still be there: a scan that finds nothing is a scan that is broken.
        assert INJECTED_FAULT in [h[1] for h in hits], (dll, hits)
        for rva, enc in hits:
            assert enc == INJECTED_FAULT, ("%s: store to address 0 at RVA %X (%s)" % (dll, rva, enc))
