#!/usr/bin/env python3
"""Runs the stand-in of tests/stand-in in Wine and recompiled, until its picture holds still, and compares the two pixel for pixel.

Usage: test_wine.py      needs Docker, tests/stand-in/make.sh and the build in build-stand-in/ubuntu
"""
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME, WIDTH, HEIGHT = os.path.join(ROOT, 'work', 'stand-in'), 640, 480


def pixels(path):
    with open(path, 'rb') as f:
        kind, size, most, data = f.read().split(b'\n', 3)
    width, height = map(int, size.split())
    if (kind, most) != (b'P6', b'255') or width < WIDTH or height < HEIGHT:
        sys.exit(f'FAIL {path}: not a picture of the screen')
    return [data[y * width * 3:(y * width + WIDTH) * 3] for y in range(HEIGHT)]


def main():
    out = os.path.join(ROOT, 'work', 'wine-stand-in')
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(os.path.join(out, 'save'))
    subprocess.run([os.path.join(ROOT, 'tools', 'winetest', 'run.sh'), GAME, out, '', '15'], check=True, env=dict(os.environ, PROGRAM='stand-in.exe', FORMAT='ppm'))
    subprocess.run([os.path.join(ROOT, 'build-stand-in', 'ubuntu', 'stand-in'), '--headless', '--save', os.path.join(out, 'save'), '--shots', out, '--script', '5000:shot,5100:end', GAME],
                   check=True, stderr=subprocess.DEVNULL)
    shots = [n for n in os.listdir(out) if n.startswith('shot')]
    theirs, ours = pixels(os.path.join(out, 'wine015.ppm')), pixels(os.path.join(out, shots[0]))
    other = sum(a[i:i + 3] != b[i:i + 3] for a, b in zip(theirs, ours) for i in range(0, WIDTH * 3, 3))
    print(f'{"FAIL" if other else "ok  "} the stand-in in Wine and recompiled: {other} of {WIDTH * HEIGHT} pixels differ')
    sys.exit(bool(other))


if __name__ == '__main__':
    main()
