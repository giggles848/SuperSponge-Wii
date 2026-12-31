#!/usr/bin/env python3
"""Builds SuperSponge for Wii from your own SBSPSS source tree.

    python build_all.py <source tree>

The result is in <source tree>/sd. Copy what is inside it to the root of your
SD card. Windows only.

Set DEVKITPRO_WIN if devkitPro is not in C:\\devkitPro, and GCCDIR if the
MinGW-w64 compiler is not in C:\\msys64\\mingw64\\bin.
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
MOVIES = ('thq.str', 'climax.str', 'intro.str')


def step(text):
    print('\n== ' + text, flush=True)


def run(args, cwd, env=None):
    if subprocess.run([str(a) for a in args], cwd=cwd, env=env).returncode != 0:
        sys.exit('That step failed. The messages above say why.')


def find_file(tree, name):
    """Returns the first file called name, ignoring case and earlier output."""
    for folder, subfolders, files in os.walk(tree):
        subfolders[:] = sorted(d for d in subfolders if d not in ('.git', 'sd'))
        for f in sorted(files):
            if f.lower() == name:
                return Path(folder) / f
    return None


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    tree = Path(sys.argv[1]).resolve()
    devkit = Path(os.environ.get('DEVKITPRO_WIN', r'C:\devkitPro'))
    gccdir = Path(os.environ.get('GCCDIR', r'C:\msys64\mingw64\bin'))
    bash = devkit / 'msys2' / 'usr' / 'bin' / 'bash.exe'
    gxx = gccdir / 'g++.exe'

    # Check everything first, so a long build does not fail near the end.
    missing = []
    if not (tree / 'makefile.gfx').is_file():
        missing.append('the SBSPSS source tree (no makefile.gfx in %s)' % tree)
    if not bash.is_file():
        missing.append('devkitPro (no %s)' % bash)
    if not gxx.is_file():
        missing.append('MinGW-w64 g++ (no %s)' % gxx)
    if not shutil.which('git'):
        missing.append('Git')
    try:
        import numpy, PIL  # noqa: F401, used by tools/make_screens.py
    except ImportError:
        missing.append('Pillow and NumPy (python -m pip install pillow numpy)')
    if missing:
        sys.exit('Missing:\n  ' + '\n  '.join(missing))

    step('Copying the Wii files into the source tree')
    if tree != HERE:
        for name in ('source', 'include', 'Utils', 'tools'):
            shutil.copytree(HERE / name, tree / name, dirs_exist_ok=True)
        for name in ('Makefile.wii', 'build_data_wii.bat', 'build_wii.bat'):
            shutil.copy2(HERE / name, tree / name)

    step('Applying the Wii patch')
    patch = str(HERE / 'patches' / 'wii-port.patch')
    apply = ['git', 'apply', '--unidiff-zero', '--ignore-whitespace']
    applied = subprocess.run(apply + ['--reverse', '--check', patch], cwd=tree,
                             capture_output=True).returncode == 0
    if applied:
        print('Already applied.')
    else:
        run(apply + [patch], tree)

    step('Building the compressor')
    env = dict(os.environ, GCCDIR=str(gccdir))
    run(['cmd', '/c', tree / 'Utils' / 'lznp' / 'build_lznp.bat'], tree, env)

    step('Building the game data (this takes several minutes)')
    run(['cmd', '/c', tree / 'build_data_wii.bat'], tree)
    biglump = tree / 'out' / 'USA' / 'DEBUG' / 'version' / 'CD' / 'BigLump.Bin'
    if not biglump.is_file():
        sys.exit('No BigLump.Bin. See build_data_wii.log in the source tree.')

    step('Building the game')
    env = dict(os.environ, CHERE_INVOKING='1')
    run([bash, '-l', '-c', 'make -f Makefile.wii -j4'], tree, env)

    sd = tree / 'sd'
    app = sd / 'apps' / 'supersponge'
    data = sd / 'supersponge'
    app.mkdir(parents=True, exist_ok=True)
    data.mkdir(parents=True, exist_ok=True)

    step('Packing the speech clips')
    packer = tree / 'build' / 'pack_speech.exe'
    env = dict(os.environ, PATH=str(gccdir) + os.pathsep + os.environ['PATH'])
    run([gxx, '-O2', '-static', '-o', packer,
         tree / 'Utils' / 'wii_speech' / 'pack_speech.cpp'], tree, env)
    run([packer, tree / 'source' / 'sound',
         tree / 'data' / 'Streams' / 'Speech' / 'Eng', data / 'SPEECH.BIN'], tree)

    step('Drawing the notice and quit screens')
    run([sys.executable, tree / 'tools' / 'make_screens.py',
         tree / 'out' / 'USA', data], tree)

    step('Filling the SD folder')
    shutil.copy2(tree / 'supersponge.dol', app / 'boot.dol')
    shutil.copy2(HERE / 'apps' / 'supersponge' / 'meta.xml', app / 'meta.xml')
    shutil.copy2(HERE / 'apps' / 'supersponge' / 'icon.png', app / 'icon.png')
    shutil.copy2(biglump, data / 'BIGLUMP.BIN')
    not_found = []
    for name in MOVIES:
        source = find_file(tree, name)
        if source:
            shutil.copy2(source, data / name)
            print('%s from %s' % (name, source))
        else:
            not_found.append(name)

    print('\nDone. Copy what is inside %s to the root of your SD card.' % sd)
    if not_found:
        print('These movies were not found in your tree. Add them to %s:\n  %s'
              % (data, '\n  '.join(not_found)))


if __name__ == '__main__':
    main()
