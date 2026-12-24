# SPDX-License-Identifier: GPL-2.0-or-later
"""The skeletons for closeup.py: bones, parents, where each joint is and the first standing pose -> work/CLASS/rig.json. python -I tools/rigs.py"""
import sys, json, numpy as np; sys.path.insert(0, 'D:/d2r-classes/tools')
from anim import Rig; from clips import CLASSES
for c in CLASSES:
    r = Rig(f'D:/d2r-classes/raw/data/data/hd/character/player/{c}/skeleton/{c}.skeleton'); C = np.load(f'D:/d2r-classes/work/{c}/clips.npz'); assert json.loads(str(C['names'])) == list(r.names)
    json.dump(dict(names=list(r.names), parent=[int(x) for x in r.parent], rest=np.linalg.inv(r.inv)[:, 3, :3].tolist(), std=C['c_F_STD'][0].tolist()), open(f'D:/d2r-classes/work/{c}/rig.json', 'w'))
