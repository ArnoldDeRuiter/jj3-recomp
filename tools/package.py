#!/usr/bin/env python3
"""Gather what a target needs into BUILD/package/. Usage: package.py TARGET BUILD [GAME_DIR]"""
import gzip
import io
import json
import os
import shutil
import sys
import tarfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
APP, VERSION = 'org.jazzrecompiled', '1.0.0'
SDL_LICENSE = 'SDL2, https://www.libsdl.org/, under the zlib license. Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>\n'


def tar_gz(entries):
    """entries: (name in the archive, bytes, mode). Dates and owners are fixed, so the same input gives the same file."""
    raw = io.BytesIO()
    folders = set()
    with tarfile.open(fileobj=raw, mode='w', format=tarfile.GNU_FORMAT) as tar:
        for name, data, mode in entries:
            parts = name.split('/')[:-1]
            for i in range(1, len(parts) + 1):
                folder = '/'.join(parts[:i])
                if folder not in folders:
                    folders.add(folder)
                    info = tarfile.TarInfo(folder)
                    info.type, info.mode = tarfile.DIRTYPE, 0o755
                    tar.addfile(info)
            info = tarfile.TarInfo(name)
            info.size, info.mode = len(data), mode
            tar.addfile(info, io.BytesIO(data))
    return gzip.compress(raw.getvalue(), mtime=0)


def ipk(path, folder, app):
    """A webOS package: an ar archive with a control and a data archive."""
    data, size = [], 0
    for base, dirs, files in os.walk(folder):
        dirs.sort()
        for name in sorted(files):
            full = os.path.join(base, name)
            with open(full, 'rb') as f:
                content = f.read()
            size += len(content)
            data.append((f'usr/palm/applications/{app}/' + os.path.relpath(full, folder), content, 0o755 if os.access(full, os.X_OK) else 0o644))
    package = json.dumps({'id': app, 'version': VERSION, 'app': app}).encode()
    data.append((f'usr/palm/packages/{app}/packageinfo.json', package, 0o644))
    control = (f'Package: {app}\nVersion: {VERSION}\nSection: misc\nPriority: optional\nArchitecture: arm\nInstalled-Size: {size}\n'
               'Maintainer: nobody <nobody@example.com>\nDescription: recompiled from your own copy\n'
               'webOS-Package-Format-Version: 2\nwebOS-Packager-Version: x.y.x\n').encode()
    with open(path, 'wb') as f:
        f.write(b'!<arch>\n')
        for name, content in (('debian-binary', b'2.0\n'), ('control.tar.gz', tar_gz([('control', control, 0o644)])), ('data.tar.gz', tar_gz(data))):
            f.write(f'{name:<16}{0:<12}{0:<6}{0:<6}{"100644":<8}{len(content):<10}`\n'.encode() + content + b'\n' * (len(content) % 2))


def add_windows_game(folder, game):
    """A Windows game keeps its folders and the case of its names."""
    shutil.copytree(game, os.path.join(folder, 'game'))


def windows_game(target, build, game):
    """Battery Check and Jazz Jackrabbit 2: one program named after the game, no memory image."""
    with open(os.path.join(build, 'program'), encoding='utf-8') as f:
        name, title = f.read().splitlines()[:2]
    app = f'{APP}.{name.replace("-", "")}'
    package = os.path.join(build, 'package')
    shutil.rmtree(package, ignore_errors=True)
    folder = os.path.join(package, *{'switch': ('switch', name), 'webos': ('app',)}.get(target, (name,)))
    os.makedirs(folder)
    main_file = {'switch': name + '.nro', 'windows': name + '.exe'}.get(target, name)
    shutil.copy(os.path.join(build, main_file), folder)
    return app, title, name, main_file, package, folder


def main():
    target, build = sys.argv[1:3]
    game = sys.argv[3] if len(sys.argv) > 3 else None
    with open(os.path.join(build, 'program'), encoding='utf-8') as f:
        name, title = f.read().splitlines()[:2]
    app = f'{APP}.{name.replace("-", "")}'
    package = os.path.join(build, 'package')
    shutil.rmtree(package, ignore_errors=True)
    folder = os.path.join(package, *{'switch': ('switch', name), 'webos': ('app',)}.get(target, (name,)))
    os.makedirs(folder)
    main_file = {'switch': name + '.nro', 'windows': name + '.exe'}.get(target, name)
    shutil.copy(os.path.join(build, main_file), folder)
    if target == 'macos' and os.path.isdir('/opt/SDL2.framework'):
        shutil.copytree('/opt/SDL2.framework', os.path.join(folder, 'SDL2.framework'), symlinks=True)
    if target == 'webos':
        sysroot = os.path.join(os.environ['WEBOS_SDK'], 'arm-webos-linux-gnueabi', 'sysroot')
        os.makedirs(os.path.join(folder, 'lib'))
        shutil.copy(os.path.join(sysroot, 'usr', 'lib', 'libSDL2-2.0.so.0'), os.path.join(folder, 'lib'))
        shutil.copy(os.path.join(ROOT, 'cmake', 'targets', 'icon.png'), folder)
        info = {'id': app, 'version': VERSION, 'vendor': 'recompiled from your own copy', 'type': 'native', 'main': main_file, 'title': title,
                'icon': 'icon.png', 'largeIcon': 'icon.png', 'requiredPermissions': []}
        with open(os.path.join(folder, 'appinfo.json'), 'w', encoding='utf-8') as f:
            json.dump(info, f, indent=1)
    if target in ('webos', 'windows', 'switch', 'macos'):
        with open(os.path.join(folder, 'SDL2-license.txt'), 'w', encoding='utf-8') as f:
            f.write(SDL_LICENSE)
    if game:
        shutil.copytree(game, os.path.join(folder, 'game'))       # the game keeps its folders and the case of its names
    result = folder
    if target == 'webos':
        result = os.path.join(package, f'{app}_{VERSION}_arm.ipk')
        ipk(result, folder, app)
    print(f'packaged {os.path.relpath(result, build)}' + (' WITH your copy of the game: do not share it' if game else ''))


if __name__ == '__main__':
    main()
