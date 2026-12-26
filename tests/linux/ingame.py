#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The in-game tests (tests/ingame/*.lua) in the native Linux game, a few games side by side.

  python3 tests/linux/ingame.py GAME_DIR HOME_DIR [--jobs 3] [--first 0] [--only REGEX] [--skip REGEX] [--set tbc.x=0 ..] [--out DIR]

GAME_DIR has the mod in it (tools/linux/deploy.sh), HOME_DIR is a home folder with the test saves (tests/saves and the ones
the tests name). Neither is written to: every job gets a folder of its own under /var/tmp/pstf-jobs, with links to the game's
data. Save, variables, ini values, what to wait for and how long come from the run line in each test's header (or in
CLAUDE.md), so there is no second list of tests. One line per test: ok, FAIL (the test's own word), CRASH, no end, no save.
Exit 0 = all ok. Logs: DIR/<test>.log (default build/linux-ingame).
--part LUA (may be given more than once) = runs each test once per part, with that line of Lua in front of it: a long list of
spells in pieces, side by side (--only '^spell_areas\\.' --part "pstfAreaOnly='SPWI502'" --part ..). Logs: <test>-1, <test>-2 ..
--make DIR.. = only makes such folders (DIR/game, DIR/home) and runs nothing: the two games of tools/mp/mp_lib.ps1.
"""
import argparse
import os
import queue
import re
import shutil
import signal
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
USER = '.local/share/Planescape Torment - Enhanced Edition'


def run_line(name, text, doc):
    """The launch line of a test -> dict(save, until, env, timeout, ini), None = it has none (a helper, a recording)."""
    flat = re.sub(r'\s+', ' ', re.sub(r'\n\s*--\s*', ' ', text[:5000]))
    for source in (flat, doc):
        m = re.search(r"-Save (\S+) (?:-\w+ )*-Lua tests\\ingame\\" + re.escape(name) + r'(.{0,400})', source)
        if not m:
            continue
        rest = m.group(2)
        until = re.search(r"-Until '([^']+)'", rest)
        if not until:
            return None
        env = re.search(r'-Env @\{([^}]*)\}', rest)
        timeout = re.search(r'-Timeout (\d+)', rest)
        before = source[max(0, m.start() - 260):m.start()]
        ini = re.findall(r"with_ini\.ps1 (?:-AllOff )?-Set ('[^']+'(?: ?, ?'[^']+')*)", before)
        return {'alloff': 'with_ini.ps1 -AllOff' in before, 'save': m.group(1).strip("'"), 'until': until.group(1),
                'env': dict(re.findall(r"(\w+) ?= ?'([^']*)'", env.group(1))) if env else {},
                'timeout': int(timeout.group(1)) if timeout else 150,
                'ini': re.findall(r"'([^']+)'", ini[-1]) if ini else []}
    return None


def all_off(ini):
    """Every 0/1 switch 0 but [dev], as tools/with_ini.ps1 -AllOff."""
    keep, section, out = ('lighting.debug', 'smooth.frame_rate', 'locks.retry_hours'), '', []
    for line in ini.split('\n'):
        s = re.match(r'\[(.+)\]', line)
        section = s.group(1) if s else section
        k = re.match(r'(\w+)=1$', line)
        off = k and section != 'dev' and section + '.' + k.group(1) not in keep
        out.append(k.group(1) + '=0' if off else line)
    return '\n'.join(out)


def set_ini(path, values):
    lines, section, left = open(path, encoding='utf-8').read().split('\n'), '', dict(v.split('=', 1) for v in values)
    for i, line in enumerate(lines):
        s = re.match(r'\[(.+)\]', line)
        if s:
            section = s.group(1)
        k = re.match(r'(\w+)\s*=', line)
        if k and section + '.' + k.group(1) in left:
            lines[i] = k.group(1) + '=' + left.pop(section + '.' + k.group(1))
    if left:
        raise SystemExit('ingame: no such key in the ini: ' + ', '.join(left))
    open(path, 'w', encoding='utf-8').write('\n'.join(lines))


class Job:
    def __init__(self, where, game, home):
        self.dir = where
        self.game, self.home = self.dir + '/game', self.dir + '/home'
        shutil.rmtree(self.dir, ignore_errors=True)
        os.makedirs(self.game + '/pst_forever')
        for f in os.listdir(game):
            if f in ('Torment', 'libpst_forever.so', 'pst_forever.sh', 'engine.lua'):
                shutil.copy2(game + '/' + f, self.game)
            elif f not in ('pst_forever', 'pst_forever.out'):
                os.symlink(game + '/' + f, self.game + '/' + f)
        for f in os.listdir(game + '/pst_forever'):
            if f not in ('logs', 'cache') and not f.startswith('pst_forever.ini'):
                os.symlink(game + '/pst_forever/' + f, self.game + '/pst_forever/' + f)
        self.ini = open(ROOT + '/data/pst_forever.ini', encoding='utf-8').read().replace('\r', '')
        shutil.copytree(home + '/' + USER, self.home + '/' + USER)
        self.lua = open(self.home + '/' + USER + '/Baldur.lua', encoding='utf-8').read()
        with open(self.game + '/pst_forever/pst_forever.ini', 'w', encoding='utf-8') as f:
            f.write(self.ini)
        self.lua = re.sub(r"('Volume Ambients',)'\d+'", r"\1'60'", self.lua)  # at 0 the engine starts no ambient sound: no rain to test

    def run(self, name, t, out):
        script = ROOT + '/tests/ingame/' + t['file']
        if t['part']:
            text = open(script, encoding='utf-8').read()
            script = self.dir + '/part.lua'
            open(script, 'w', encoding='utf-8').write(t['part'] + '\n' + text)
        with open(self.game + '/pst_forever/pst_forever.ini', 'w', encoding='utf-8') as f:
            f.write(all_off(self.ini) if t['alloff'] else self.ini)
        set_ini(self.game + '/pst_forever/pst_forever.ini', t['ini'])
        with open(self.home + '/' + USER + '/Baldur.lua', 'w', encoding='utf-8') as f:
            f.write(self.lua)
        if not any(s.startswith(t['save']) for s in os.listdir(self.home + '/' + USER + '/save')):
            return 'no save ' + t['save'], []
        env = dict(os.environ, **t['env'])
        for k, v in t['env'].items():
            if '<' in v or k == 'PSTF_SHOT_DIR':
                env[k] = self.dir + '/shots'
                os.makedirs(env[k], exist_ok=True)
        cmd = ['bash', ROOT + '/tools/linux/launch.sh', self.game, '--home', self.home, '--save', t['save'], '--lua', script,
               '--until', t['until'] + '|CRASH \\(', '--timeout', str(t['timeout']), '--close']
        with open(out + '/' + name[:-4] + '.launch', 'w') as f:
            p = subprocess.Popen(cmd, env=env, stdout=f, stderr=subprocess.STDOUT, start_new_session=True)
            try:
                code = p.wait(t['timeout'] + 60)
            except subprocess.TimeoutExpired:
                os.killpg(p.pid, signal.SIGKILL)
                code = 1
        log = self.game + '/pst_forever/logs/'
        text = ''
        for f in ('pst_forever.log', 'combat.log'):
            if os.path.exists(log + f):
                shutil.copy(log + f, out + '/' + name[:-4] + ('.log' if f[0] == 'p' else '.combat.log'))
                if f[0] == 'p':
                    text = open(log + f, encoding='utf-8', errors='replace').read()
        bad = [l for l in text.split('\n') if re.search(r'CRASH \(|\bfaulted|TEST FAIL|test tick error', l) and 'PSTF_FAULT' not in l]
        if 'CRASH (' in text or 'faulted' in text:
            return 'CRASH', bad
        if bad:
            return 'FAIL', bad
        return {0: 'ok', 2: 'closed by itself'}.get(code, 'no end in %d s' % t['timeout']), text.strip().split('\n')[-1:] if code else []


def main():
    a = argparse.ArgumentParser()
    a.add_argument('game')
    a.add_argument('home')
    a.add_argument('--jobs', type=int, default=3)
    a.add_argument('--first', type=int, default=0)  # number of the first job: a second run at the same time takes others
    a.add_argument('--only', default='')
    a.add_argument('--skip', default='^$')
    a.add_argument('--set', nargs='*', default=[])
    a.add_argument('--part', action='append', default=[])
    a.add_argument('--slow', type=float, default=1)  # this many times the tests' own time limits (software rendering)
    a.add_argument('--make', nargs='*')
    a.add_argument('--out', default=ROOT + '/build/linux-ingame')
    o = a.parse_args()
    if o.make:
        for d in o.make:
            Job(d, o.game.rstrip('/'), o.home.rstrip('/'))
        return 0
    doc = re.sub(r'\s+', ' ', open(ROOT + '/CLAUDE.md', encoding='utf-8').read())
    todo = queue.Queue()
    for f in sorted(os.listdir(ROOT + '/tests/ingame')):
        if not f.endswith('.lua') or not re.search(o.only, f) or re.search(o.skip, f):
            continue
        t = run_line(f, open(ROOT + '/tests/ingame/' + f, encoding='utf-8', errors='replace').read(), doc)
        if t:
            nine = ['party.size=9'] if t['save'] == '000000201' else []  # that save's party has nine members
            # Each game sizes its HD cache by the free RAM it sees at the start; side by side that is more than there is.
            small = ['hires.cache_mb=512'] if o.jobs > 1 and not re.match('hires_(memory|preload|crowd)', f) else []
            t['ini'] = nine + small + t['ini'] + o.set
            t['timeout'] = int(t['timeout'] * o.slow)
            for k, part in enumerate(o.part or ['']):
                todo.put((f if not part else '%s-%d.lua' % (f[:-4], k + 1), dict(t, file=f, part=part)))
    os.makedirs(o.out, exist_ok=True)
    total, results, lock = todo.qsize(), {}, threading.Lock()

    def work(n):
        time.sleep(4 * (n - o.first))  # not all at the start menu at once
        job = Job('/var/tmp/pstf-jobs/%d' % n, o.game.rstrip('/'), o.home.rstrip('/'))
        while True:
            try:
                name, t = todo.get_nowait()
            except queue.Empty:
                return
            t0 = time.time()
            what, lines = job.run(name, t, o.out)
            with lock:
                results[name] = what
                print('%-28s %-8s %3.0f s' % (name, what, time.time() - t0))
                for l in lines[:3]:
                    print('      ' + l[:230])
                sys.stdout.flush()

    threads = [threading.Thread(target=work, args=(o.first + n,)) for n in range(min(o.jobs, total))]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    good = sum(v == 'ok' for v in results.values())
    print('ingame: %d of %d ok' % (good, total))
    return 0 if good == total else 1


if __name__ == '__main__':
    sys.exit(main())
