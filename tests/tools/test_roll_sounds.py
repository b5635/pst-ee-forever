# SPDX-License-Identifier: GPL-2.0-or-later
"""The skipped roll sounds start in the full ones where the roll panel's clock goes on a skip (d20.h kSkipOk, kSkipFail)."""
import os
import re
import wave

import pytest

np = pytest.importorskip("numpy")
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def mono(name):
  with wave.open(os.path.join(ROOT, "sounds", name + ".wav")) as w:
    assert (w.getsampwidth(), w.getnchannels(), w.getframerate()) == (2, 2, 48000)
    x = np.frombuffer(w.readframes(w.getnframes()), "<i2").astype(float).reshape(-1, 2).mean(1)
  return x[: len(x) // 6 * 6].reshape(-1, 6).mean(1)  # 8 kHz


@pytest.mark.parametrize("name,const", [("check_success", "kSkipOk"), ("check_failed", "kSkipFail")])
def test_skip_point(name, const):
  with open(os.path.join(ROOT, "src", "modules", "rolls", "d20.h"), encoding="utf-8") as f:
    want = int(re.search(const + r" = (\d+)", f.read()).group(1))
  full, cut = mono(name), mono(name + "_skipped")
  n = len(full) + len(cut)
  corr = np.fft.irfft(np.fft.rfft(full, n) * np.conj(np.fft.rfft(cut, n)), n)[: len(full)]
  assert abs(corr.argmax() / 8.0 - want) <= 5
