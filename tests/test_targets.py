#!/usr/bin/env python3
"""Every target has to play the test script with the same pictures and sound as Ubuntu, down to the byte.

Usage: test_targets.py GAME_DIR [target ...]     builds in build-jj3/TARGET, script tests/jj3.txt
       test_targets.py GAME_DIR --levels [target ...]   the same with tests/levels.txt: three levels from start to exit
       test_targets.py GAME_DIR --basement [target ...]   the same with tests/basement.txt: the castle's basement, at 320x240 as it is long
       test_targets.py --stand-in [target ...]   the program of tests/stand-in/make.sh, builds in build-stand-in/TARGET
Without a build for Ubuntu, what one played before in work/ is the reference.
Each run starts in the first level at 640x480 (a JAZZ3D.ini in its save folder says so), so the emulated targets finish.
Emulators: qemu in the build container, Wine, and Chrome for wasm.
"""
import filecmp
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tests'))
DATE, TIME, MAP = '1999-06-15', '12:00:00', 'jvillage.unr'
ARMEL = '/opt/armel/lib/arm-linux-gnueabi:/opt/armel/usr/lib/arm-linux-gnueabi:/opt/webos/arm-webos-linux-gnueabi/sysroot/usr/lib'
QEMU = {'raspberrypi': ['qemu-aarch64'], 'webos': ['qemu-arm', '-L', '/opt/armel', '-E', 'LD_LIBRARY_PATH=' + ARMEL]}
TARGETS = ['raspberrypi', 'windows', 'webos', 'wasm', 'switch', 'macos']


PROGRAM, SIZE = 'jj3', (640, 480)


def arguments(script, out, sep='/'):
    return ['--headless', '--save', out + sep + 'save', '--shots', out, '--audio', out + sep + 'audio.raw', '--date', DATE, '--time', TIME,
            *(['--args', MAP] if PROGRAM == 'jj3' else []), '--script', script]


def small_settings(game, save):
    """The game's JAZZ3D.ini with a small window and the music on, where the runtime looks first."""
    with open(os.path.join(game, 'System', 'JAZZ3D.ini'), 'rb') as f:
        text = f.read()
    text = re.sub(rb'(?m)^WindowedViewportX=\d+', b'WindowedViewportX=%d' % SIZE[0], text)
    text = re.sub(rb'(?m)^WindowedViewportY=\d+', b'WindowedViewportY=%d' % SIZE[1], text)
    text = re.sub(rb'(?m)^MusicVolume=0(?=\r?$)', b'MusicVolume=160', text)
    os.makedirs(os.path.join(save, 'System'), exist_ok=True)
    with open(os.path.join(save, 'System', 'JAZZ3D.ini'), 'wb') as f:
        f.write(text)


def command(builds, target, game, script, out, work):
    """The command that plays the script on this machine, its environment, or why it cannot."""
    build = os.path.join(builds, target)
    if not os.path.isdir(build):                         # Docker would make an empty one, owned by root
        return None, 'is not built'
    if target in QEMU and os.uname().machine != 'aarch64':
        user = f'{os.getuid()}:{os.getgid()}'
        return ['docker', 'run', '--rm', '--network', 'none', '--user', user, '-v', f'{build}:/build:ro', '-v', f'{game}:/game:ro', '-v', f'{out}:/work',
                'jazz-build-' + target, *QEMU[target], '/build/' + PROGRAM, *arguments(script, '/work'), '/game'], None
    if target == 'windows' and os.name != 'nt':
        if not shutil.which('wine'):
            return None, 'needs Wine'
        env = dict(os.environ, WINEPREFIX=os.path.join(work, 'wine'), WINEDEBUG='-all', WINEDLLOVERRIDES='mscoree,mshtml=;winedbg.exe=d')
        return ['wine', os.path.join(build, PROGRAM + '.exe'), *arguments(script, 'Z:' + out), 'Z:' + game], env
    if target == 'macos' and sys.platform != 'darwin':
        return None, 'needs a Mac'
    if target == 'switch':
        return None, 'needs a Switch'
    return [os.path.join(build, PROGRAM + ('.exe' if target == 'windows' else '')), *arguments(script, out), game], None


def play(builds, target, game, script, work):
    """Returns the folder with what the target drew and played, or the reason there is none."""
    out = os.path.join(work, target)
    shutil.rmtree(out, ignore_errors=True)
    if PROGRAM == 'jj3':
        small_settings(game, os.path.join(out, 'save'))
    else:
        os.makedirs(os.path.join(out, 'save'))
    if target == 'wasm':
        import browser
        return browser.play(os.path.join(builds, 'wasm'), game, out, arguments(script, '/jazz/out'))
    run, env = command(builds, target, game, script, out, work)
    if run is None:
        return None, env
    with open(os.path.join(out, 'log'), 'w', encoding='utf-8') as log:
        code = subprocess.run(run, env=env, stdout=log, stderr=log, stdin=subprocess.DEVNULL, check=False).returncode
    return (out, None) if code == 0 else (None, f'stopped with {code}, see {out}/log')


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    global PROGRAM, MAP, SIZE
    game, script = os.path.abspath(sys.argv[1]), os.path.join(ROOT, 'tests', 'jj3.txt')
    if sys.argv[1] == '--stand-in':
        PROGRAM, game, script = 'stand-in', os.path.join(ROOT, 'work', 'stand-in'), os.path.join(ROOT, 'tests', 'stand-in', 'stand-in.txt')
    builds, work = os.path.join(ROOT, 'build-' + PROGRAM), os.path.join(ROOT, 'work', 'targets-' + PROGRAM)
    names, last = sys.argv[2:], None                     # last: the level the script has to come to
    if '--levels' in names:
        names.remove('--levels')
        script, work, last = os.path.join(ROOT, 'tests', 'levels.txt'), os.path.join(ROOT, 'work', 'levels'), 'jcastlebas'
    elif '--basement' in names:
        names.remove('--basement')
        script, work, last = os.path.join(ROOT, 'tests', 'basement.txt'), os.path.join(ROOT, 'work', 'basement'), 'jcastle'
        MAP, SIZE = 'JCastleBas.unr', (320, 240)
    with open(script, encoding='utf-8') as f:
        script = ''.join(line.strip() for line in f if not line.startswith('#'))
    targets = [t for t in names or TARGETS if t != 'ubuntu']
    if os.path.isdir(os.path.join(builds, 'ubuntu')):
        reference, why = play(builds, 'ubuntu', game, script, work)
    else:                                                # on GitHub another machine played it
        reference, why = os.path.join(work, 'ubuntu'), None
    if not reference:
        sys.exit(f'FAIL ubuntu       {why}')
    if last:
        with open(os.path.join(reference, 'log'), encoding='utf-8') as f:
            if f', {last}: arrived' not in f.read().lower():
                sys.exit(f'FAIL ubuntu       never came to {last}, see {reference}/log')
    files = sorted(n for n in os.listdir(reference) if n.endswith(('.ppm', '.raw')))
    print(f'ok   ubuntu       {len(files) - 1} pictures and the sound: the reference', flush=True)
    bad = 0
    for target in targets:
        out, why = play(builds, target, game, script, work)
        if not out:
            needs = why.startswith('needs')
            bad |= not needs
            print(f'{"skip" if needs else "FAIL"} {target:<12} {why}', flush=True)
            continue
        got = sorted(n for n in os.listdir(out) if n.endswith(('.ppm', '.raw')))
        _, wrong, missing = filecmp.cmpfiles(reference, out, files, shallow=False)
        extra = sorted(set(got) - set(files))
        good = not (wrong or missing or extra)
        bad |= not good
        print(f'{"ok  " if good else "FAIL"} {target:<12} ' + ('the same as ubuntu' if good else
              f'{len(wrong)} differ, {len(missing)} missing, {len(extra)} extra; first: {min(wrong + missing + extra)}'), flush=True)
    sys.exit(bad)


if __name__ == '__main__':
    main()
