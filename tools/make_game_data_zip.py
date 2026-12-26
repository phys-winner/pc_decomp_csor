"""Pack the player's own game files into one ZIP for the launcher.

python tools/make_game_data_zip.py --game C:/Games/Cryostasis --ru RUSSIAN_FILES --out DIR [--deflate 30]

Stored by default: the launcher can install it or play it in place. --deflate N packs the files and keeps the result
only if it is at least N percent smaller; such an archive has to be unpacked by the launcher.

Name: cryostasis-game-data-eng-rus-md5_<md5 of the finished file>.zip (the launcher checks the sum from the name).
The archive holds game files: it stays outside the repository and the APK.
"""
import argparse, collections, hashlib, os, sys, zipfile, zlib
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

PREFIX = 'cryostasis-game-data-eng-rus-md5_'
# Written by the GOG installer or by us on this PC, not part of the game.
SKIP = ('.i64', '.id0', '.id1', '.id2', '.nam', '.til', '.lnk')
RU = {'01_text/RU': 'Data/Scripts/Text/RU', '02_interface_textures/RU': 'Data/Textures/Interface/Text/RU',
      '03_voiceover/RU': 'Data/Sounds/voiceover/RU'}


def real_case(root, rel):
    """The spelling the game folder already uses, so that one folder does not get two names."""
    out, cur = [], root
    for part in rel.split('/'):
        hit = next((e for e in (os.listdir(cur) if cur.is_dir() else ()) if e.lower() == part.lower()), part)
        out.append(hit); cur = cur / hit
    return '/'.join(out)


def collect(game, ru):
    files = {}
    for p in game.rglob('*'):
        rel = p.relative_to(game).as_posix()
        if p.is_file() and p.suffix.lower() not in SKIP and not rel.lower().startswith('unins000.'):
            files[rel] = p
    seen = {r.lower() for r in files}
    for src, dst in RU.items():
        base, target, n = ru / src, real_case(game, dst), 0
        for p in base.rglob('*'):
            if p.is_file():
                rel = target + '/' + p.relative_to(base).as_posix()
                if rel.lower() in seen: sys.exit('already in the game: ' + rel)
                seen.add(rel.lower()); files[rel] = p; n += 1
        print(target, n, 'files')
        if not n: sys.exit('no Russian files in %s' % base)
    return files


def squeeze(path):
    raw = Path(path).read_bytes(); c = zlib.compressobj(9, zlib.DEFLATED, -15)
    out = c.compress(raw) + c.flush()
    return zlib.crc32(raw), len(raw), out if len(out) < len(raw) else None


def write_deflated(part, files, jobs=6):
    """Files are packed in parallel and written in order, a few at a time to keep memory low."""
    names, waiting, raw_total = iter(sorted(files, key=str.lower)), collections.deque(), 0
    with zipfile.ZipFile(part, 'w', zipfile.ZIP_STORED, allowZip64=True) as z, ProcessPoolExecutor(jobs) as pool:
        while True:
            while len(waiting) < 4 * jobs and (rel := next(names, None)): waiting.append((rel, pool.submit(squeeze, str(files[rel]))))
            if not waiting: break
            rel, job = waiting.popleft(); crc, size, data = job.result(); raw_total += size
            if data is None: z.write(files[rel], rel); continue
            i = zipfile.ZipInfo.from_file(files[rel], rel)
            i.compress_type = zipfile.ZIP_DEFLATED; i.CRC, i.file_size, i.compress_size = crc, size, len(data)
            i.header_offset = z.fp.tell(); z.fp.write(i.FileHeader(False)); z.fp.write(data)
            z.start_dir = z.fp.tell(); z._didModify = True; z.filelist.append(i); z.NameToInfo[rel] = i
    return raw_total


def main():
    a = argparse.ArgumentParser(); a.add_argument('--deflate', type=float, metavar='PERCENT')
    a.add_argument('--game', type=Path, required=True)
    a.add_argument('--ru', type=Path, default=Path('build/ru'))
    a.add_argument('--out', type=Path, required=True)
    a = a.parse_args()
    files = collect(a.game, a.ru); a.out.mkdir(parents=True, exist_ok=True)
    part = a.out / (PREFIX + ('part.tmp' if a.deflate is None else 'packed.tmp'))
    if a.deflate is None:
        with zipfile.ZipFile(part, 'w', zipfile.ZIP_STORED, allowZip64=True) as z:
            for rel in sorted(files, key=str.lower): z.write(files[rel], rel)
    else:
        raw = write_deflated(part, files); saved = 100 * (1 - part.stat().st_size / raw)
        print('raw', raw, 'packed', part.stat().st_size, 'saved %.1f %%' % saved)
        if saved < a.deflate: part.unlink(); return print('not worth it, nothing kept')
    with open(part, 'rb') as f: md5 = hashlib.file_digest(f, 'md5').hexdigest()
    out = a.out / ('%s%s.zip' % (PREFIX, md5))
    os.replace(part, out)
    print('files', len(files), 'bytes', out.stat().st_size); print(out)


if __name__ == '__main__':
    main()
