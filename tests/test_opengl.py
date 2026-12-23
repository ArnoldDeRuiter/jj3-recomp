#!/usr/bin/env python3
"""OpenGL ES (as on the Pi, the TV and the Switch) and WebGL have to draw the test script as desktop OpenGL does, but for rounding.

Usage: test_opengl.py GAME_DIR   uses build-jj3/ubuntu on a virtual display (Xvfb) and build-jj3/wasm in Chrome, silent
"""
import os
import shutil
import subprocess
import sys

import browser
import test_targets as targets

MOST = 1.0                                   # mean difference of a picture, of 255


def picture(path):
    with open(path, 'rb') as f:
        return f.read().split(b'\n', 3)[1:]


def difference(a, b):
    (size, _, x), (other, _, y) = picture(a), picture(b)
    return 255.0 if size != other else sum(abs(i - j) for i, j in zip(x, y)) / len(x)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    if not shutil.which('xvfb-run'):
        sys.exit('needs xvfb-run')
    game, builds, work = os.path.abspath(sys.argv[1]), os.path.join(targets.ROOT, 'build-jj3'), os.path.join(targets.ROOT, 'work', 'opengl-jj3')
    with open(os.path.join(targets.ROOT, 'tests', 'jj3.txt'), encoding='utf-8') as f:
        script = ''.join(line.strip() for line in f if not line.startswith('#'))
    bad, reference = 0, os.path.join(work, 'opengl')
    for name in ('opengl', 'opengles', 'webgl'):
        out = os.path.join(work, name)
        shutil.rmtree(out, ignore_errors=True)
        targets.small_settings(game, os.path.join(out, 'save'))
        options = [a for a in targets.arguments(script, '/jazz/out' if name == 'webgl' else out) if a != '--headless']
        if name == 'webgl':
            why = browser.play(os.path.join(builds, 'wasm'), game, out, ['--opengl', *options])[1]
        else:
            run = ['xvfb-run', '-a', '-s', '-screen 0 1280x1024x24', os.path.join(builds, 'ubuntu', 'jj3'), '--' + name, *options, game]
            with open(os.path.join(out, 'log'), 'w', encoding='utf-8') as log:
                code = subprocess.run(run, env=dict(os.environ, SDL_AUDIODRIVER='dummy'), stdout=log, stderr=log, check=False).returncode
            why = f'stopped with {code}, see {out}/log' if code else None
        shots = sorted(n for n in os.listdir(reference) if n.endswith('.ppm'))
        if not why and shots != sorted(n for n in os.listdir(out) if n.endswith('.ppm')):
            why = 'other pictures than opengl'
        if why or not shots:
            print(f'FAIL {name:<9} {why or "no pictures"}')
            bad = 1
            continue
        worst = max(difference(os.path.join(reference, n), os.path.join(out, n)) for n in shots)
        bad |= worst > MOST
        print(f'{"FAIL" if worst > MOST else "ok  "} {name:<9} {len(shots)} pictures, mean difference at most {worst:.3f}', flush=True)
    sys.exit(bad)


if __name__ == '__main__':
    main()
