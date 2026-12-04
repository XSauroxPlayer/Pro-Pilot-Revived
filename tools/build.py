"""Builds the game folder of Pro Pilot (Sierra, 1998, Italian "ProPilot Europa" 1.5.3.2) from the CD images.

Usage: python tools/build.py [--src CD1] [--cd2 CD2] [--out game]
  CD1, CD2: an image (.nrg, .iso) or a folder with the disc's files. Left out, the images in the project folder are
  told apart by their content (CD 1 has Flight\\Flight.exe, CD 2 has Train\\).

CD 1 holds the game unpacked in Flight\\; the installer only copied part of it and left the rest on the CD, which
Flight.exe finds through Sierra.Inf ([Misc] SourceDir) in the folder above its own. Here all of Flight\\ is copied and
Sierra.Inf points at the game folder itself, so no CD is needed. CD 2 holds only the videos of Lezioni di volo
(Train\\F01.avi ... F28.avi, f97 ... f99.avi): any edition's CD 2 will do (the Italian one was not found; the US one
works, with English speech). Without it the game asks for CD 2 when the lessons are opened.

    <out>\\Sierra.Inf             [Misc] SourceDir=..\\  (read from the current folder's parent)
    <out>\\Flight\\Flight.exe ...  the whole Flight folder of CD 1
    <out>\\Flight\\train\\*.avi     the videos of CD 2, if given or found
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


def need_7zip():
    if not SEVEN_ZIP.is_file():
        sys.exit(f'7-Zip not found: {SEVEN_ZIP}')


def image_files(image):
    """the lower-case paths inside a CD image (7-Zip warns about an NRG's trailer: exit code 1 is fine)"""
    need_7zip()
    r = subprocess.run([str(SEVEN_ZIP), 'l', '-ba', '-slt', str(image)], capture_output=True, text=True, errors='replace')
    return {line[7:].strip().lower() for line in r.stdout.splitlines() if line.startswith('Path = ')}


def find_images():
    """(CD 1, CD 2) among the images in the project folder (outside our own folders); CD 1 falls back to the
    unpacked CD in extracted\\"""
    cd1 = cd2 = None
    images = sorted((p for p in ROOT.rglob('*') if p.is_file() and p.suffix.lower() in ('.nrg', '.iso')
                     and not SKIP_DIRS & {d.lower() for d in p.relative_to(ROOT).parts}), key=lambda p: len(p.parts))
    for image in images:
        names = image_files(image)
        if not cd1 and 'flight\\flight.exe' in names:
            cd1 = image
        elif not cd2 and any(n.startswith('train\\') for n in names):
            cd2 = image
    if not cd1 and (ROOT / 'extracted' / 'Flight').is_dir():
        cd1 = ROOT / 'extracted'
    return cd1, cd2


def unpack(src, tmp, *paths):
    """The CD's files: from a folder as it is, from an NRG or ISO image through 7-Zip (only the given paths)."""
    if src.is_dir():
        return src
    need_7zip()
    r = subprocess.run([str(SEVEN_ZIP), 'x', '-y', f'-o{tmp}', str(src), *paths],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if r.returncode > 1:
        sys.exit(f'7-Zip could not read {src} (exit code {r.returncode})')
    return tmp


def train_folder(cd):
    """the CD's Train folder, whatever its case"""
    return next((d for d in cd.iterdir() if d.is_dir() and d.name.lower() == 'train'), None)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--src', type=Path, help='CD 1: an image (.nrg, .iso) or a folder with the CD\'s files')
    ap.add_argument('--cd2', type=Path, help='CD 2 (the lesson videos): an image or a folder')
    ap.add_argument('--out', type=Path, default=ROOT / 'game', help='the game folder to write')
    args = ap.parse_args()

    found1, found2 = find_images() if not (args.src and args.cd2) else (None, None)
    src = args.src or found1
    cd2 = args.cd2 or found2
    if not src or not src.exists():
        sys.exit('CD image not found: give it with --src')
    if cd2 and not cd2.exists():
        sys.exit(f'{cd2} not found')
    if args.out.exists():
        sys.exit(f'{args.out} exists: remove it first')

    tmp_root = ROOT / 'scratch' if (ROOT / 'scratch').is_dir() else None
    with tempfile.TemporaryDirectory(dir=tmp_root) as t:
        cd = unpack(src, Path(t), 'Flight', *GUIDES)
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

    if cd2:
        with tempfile.TemporaryDirectory(dir=tmp_root) as t:
            train = train_folder(unpack(cd2, Path(t), 'Train'))
            if not train:
                sys.exit(f'{cd2}: Train\\ not found (is it CD 2?)')
            shutil.copytree(train, args.out / 'Flight' / 'train')
        print(f'lesson videos from {cd2}')
    else:
        print('no CD 2 image: Lezioni di volo will ask for CD 2')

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
