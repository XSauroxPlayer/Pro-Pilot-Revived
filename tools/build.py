"""Builds the game folder of Pro Pilot (Sierra, 1998, Italian "ProPilot Europa" 1.5.3.2) from the CD image.

Usage: python tools/build.py [--src "Sierra Pro Pilot.nrg" | --src image.iso | --src CD\\folder] [--out game]

The CD (NRG or ISO, read by 7-Zip) holds the game unpacked in Flight\\; the installer only copied part of it and left
the rest on the CD, which Flight.exe finds through Sierra.Inf ([Misc] SourceDir) in the folder above its own. Here
all of Flight\\ is copied and Sierra.Inf points at the game folder itself, so no CD is needed:

    <out>\\Sierra.Inf             [Misc] SourceDir=..\\  (read from the current folder's parent)
    <out>\\Flight\\Flight.exe ...  the whole Flight folder of the CD
    <out>\\*.txt                  the CD's guides (ATC, check lists, first steps)

The port's own files (dinput.dll, ProPilotRevived.ini) are copied by build.bat / tools/make_dist.ps1.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE_MD5 = 'f545b57c633484b71c81ff056c7da3c8'   # Flight.exe 1.5.3.2, PE time stamp 0x35aa9a91
GUIDES = ['ATC.txt', 'Liste di controllo.txt', 'Per partire.txt']
SKIP_DIRS = {'game', 'dist', 'scratch', 'decomp', 'ghidra_project', 'wrapper', 'extracted', '.git'}
SEVEN_ZIP = Path(os.environ.get('ProgramFiles', r'C:\Program Files')) / '7-Zip' / '7z.exe'


def default_source():
    """a CD image anywhere in the project folder (outside our own folders), else the unpacked CD in extracted\\"""
    found = [p for p in ROOT.rglob('*') if p.is_file() and p.suffix.lower() in ('.nrg', '.iso')
             and not SKIP_DIRS & {d.lower() for d in p.relative_to(ROOT).parts}]
    if found:
        return min(found, key=lambda p: len(p.parts))
    return ROOT / 'extracted' if (ROOT / 'extracted' / 'Flight').is_dir() else None


def unpack(src, tmp):
    """The CD's files: from a folder as it is, from an NRG or ISO image through 7-Zip."""
    if src.is_dir():
        return src
    if not SEVEN_ZIP.is_file():
        sys.exit(f'7-Zip not found: {SEVEN_ZIP}')
    # 7-Zip warns about the NRG's trailer after the ISO volume (exit code 1 = warning): the files are fine
    r = subprocess.run([str(SEVEN_ZIP), 'x', '-y', f'-o{tmp}', str(src), 'Flight', *GUIDES],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if r.returncode > 1:
        sys.exit(f'7-Zip could not read {src} (exit code {r.returncode})')
    return tmp


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--src', type=Path, help='the CD image (.nrg, .iso) or a folder with the CD\'s files')
    ap.add_argument('--out', type=Path, default=ROOT / 'game', help='the game folder to write')
    args = ap.parse_args()

    src = args.src or default_source()
    if not src or not src.exists():
        sys.exit('CD image not found: give it with --src')
    if args.out.exists():
        sys.exit(f'{args.out} exists: remove it first')

    with tempfile.TemporaryDirectory(dir=ROOT / 'scratch' if (ROOT / 'scratch').is_dir() else None) as t:
        cd = unpack(src, Path(t))
        exe = cd / 'Flight' / 'Flight.exe'
        if not exe.is_file():
            sys.exit(f'{src}: Flight\\Flight.exe not found')
        md5 = hashlib.md5(exe.read_bytes()).hexdigest()
        if md5 != EXE_MD5:
            print(f'warning: {exe} is not the known Italian 1.5.3.2 (MD5 {md5}): the game will not be patched')

        shutil.copytree(cd / 'Flight', args.out / 'Flight')
        for name in GUIDES:
            if (cd / name).is_file():
                shutil.copy2(cd / name, args.out / name)

    # CD files come read-only: the game writes Flight.ini, joystick.ini, keyboard.ini and pilots next to Flight.exe
    for f in args.out.rglob('*'):
        if f.is_file():
            f.chmod(0o666)
    (args.out / 'Sierra.Inf').write_bytes(b'[Misc]\r\nSourceDir=..\\\r\n')

    all_files = [f for f in args.out.rglob('*') if f.is_file()]
    size = sum(f.stat().st_size for f in all_files)
    print(f'{args.out}: {len(all_files)} files, {size / 2**20:.0f} MB')


if __name__ == '__main__':
    main()
