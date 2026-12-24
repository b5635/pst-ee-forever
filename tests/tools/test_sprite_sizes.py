# SPDX-License-Identifier: GPL-2.0-or-later
"""The character maker's heroes are the size of the game's own people and shaded like them (tools/sprite_sizes.py)."""
import os
import sys

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, "tools"))
import sprite_sizes as z  # noqa: E402

pytestmark = pytest.mark.skipif(not os.path.isdir(z.sd.GAME), reason="no game here")


def test_the_games_people():
  assert [z.measure(z.stand(c, z.HEROES))["height"] for c in ("NOF", "ANN", "HUF", "HUM")] == [83, 78, 79, 80]


@pytest.mark.parametrize("name,code", z.OUR_MEN)
def test_men_stand_as_tall_as_the_games(name, code):
  assert 78 <= z.measure(z.stand(code, z.HEROES))["height"] <= 85  # townie 80, Nameless One 83, Dak'kon 84


@pytest.mark.parametrize("name,code,top", [("Amazon", "ALF", 83), ("Assassin", "SLF", 80), ("Sorceress", "CLF", 80)])
def test_women_stand_as_tall_as_the_games(name, code, top):
  assert 76 <= z.measure(z.stand(code, z.HEROES))["height"] <= top  # 77 to 79; the Amazon has a topknot of 4 px on that


@pytest.mark.parametrize("name,code", z.OUR_MEN + z.OUR_WOMEN)
def test_shading_is_the_games(name, code):
  s = z.shade(z.stand(code, z.HEROES))
  assert s["dark"] >= 26  # Vhailor and the Nameless One 27
  assert s["grain"] <= 0.27  # Annah 0.27
