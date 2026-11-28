#!/usr/bin/env python3
"""Two dumps of the golden frames (OOIDGET_GOLDEN=<dir>, .bgra files), before and after a change meant to shift something sideways by a
whole pixel: is that all that changed? Each cluster of differing pixels must be the old picture moved right by the same whole pixels,
with what lies under it unchanged. Prints each frame that is not, and exits 1 if any.
    python tools/golden_shift.py <old dir> <new dir> [--names names.json] [--shift 1] [--tol 2] [--out <dir>]
A pixel counts as explained when the new one is within --tol of the old one --shift pixels to its left, or of the old one in place (the
edge of a glyph's box, where the two coincide). Needs numpy; Pillow only for --out."""
import argparse
import json
import struct
import sys
from pathlib import Path

import numpy as np


def load(path):
    b = Path(path).read_bytes()
    w, h = struct.unpack('<II', b[:8])
    return np.frombuffer(b, dtype=np.uint8, offset=8).reshape(h, w, 4)[:, :, :3].astype(np.int16)


def clusters(mask, gap=6):
    """Bounding boxes of the differing pixels, joined when nearer than gap: a word's letters are one cluster."""
    ys, xs = np.nonzero(mask)
    boxes = []
    for y in sorted(set(ys.tolist())):
        row = np.sort(xs[ys == y])
        spans = np.split(row, np.nonzero(np.diff(row) > gap)[0] + 1)
        for s in spans:
            boxes.append([int(s[0]), y, int(s[-1]), y])
    merged = True
    while merged:
        merged = False
        out = []
        for b in boxes:
            for o in out:
                if b[0] <= o[2] + gap and b[2] >= o[0] - gap and b[1] <= o[3] + gap and b[3] >= o[1] - gap:
                    o[0], o[1], o[2], o[3] = min(o[0], b[0]), min(o[1], b[1]), max(o[2], b[2]), max(o[3], b[3])
                    merged = True
                    break
            else:
                out.append(b)
        boxes = out
    return boxes


def judge(old, new, shift, tol):
    """(what differs, how many pixels no shift explains, the clusters, each's widest reach)"""
    if old.shape != new.shape:
        return None
    diff = np.abs(old - new).max(axis=2) > 0
    moved = np.roll(old, shift, axis=1)
    moved[:, :shift] = old[:, :shift]
    from_left = np.abs(new - moved).max(axis=2) <= tol
    in_place = np.abs(new - old).max(axis=2) <= tol
    bad = diff & ~(from_left | in_place)
    return diff, bad, clusters(diff) if diff.any() else []


def shot(path, img):
    from PIL import Image
    Image.fromarray(img[:, :, ::-1].astype(np.uint8)).save(path)


def main():
    a = argparse.ArgumentParser()
    a.add_argument('old')
    a.add_argument('new')
    a.add_argument('--names')
    a.add_argument('--shift', type=int, default=1)
    a.add_argument('--tol', type=int, default=2)
    a.add_argument('--out')
    o = a.parse_args()
    old, new = Path(o.old), Path(o.new)
    names = sorted(p.stem for p in new.glob('*.bgra'))
    want = set(json.loads(Path(o.names).read_text())) if o.names else None
    same = shifted = 0
    wrong_same, exceptions, pixels = [], [], 0
    for n in names:
        q = old / f'{n}.bgra'
        if not q.exists():
            exceptions.append((n, 'no old image'))
            continue
        r = judge(load(q), load(new / f'{n}.bgra'), o.shift, o.tol)
        if r is None:
            exceptions.append((n, 'a different size'))
            continue
        diff, bad, boxes = r
        if not diff.any():
            same += 1
            if want is not None and n in want:
                wrong_same.append(n)
            continue
        if want is not None and n not in want:
            exceptions.append((n, 'changed but not among the re-recorded'))
        pixels += int(diff.sum())
        if bad.any():
            ys, xs = np.nonzero(bad)
            exceptions.append((n, f'{int(bad.sum())} of {int(diff.sum())} differing pixels unexplained, at x {xs.min()}-{xs.max()}, y {ys.min()}-{ys.max()}'))
        else:
            shifted += 1
        if o.out:
            Path(o.out).mkdir(parents=True, exist_ok=True)
            b = boxes[0]
            cut = lambda im: im[max(0, b[1] - 6):b[3] + 7, max(0, b[0] - 6):b[2] + 7]
            x, y = load(q), load(new / f'{n}.bgra')
            shot(Path(o.out) / f'{n}.png', np.concatenate([cut(x), np.full((3, cut(x).shape[1], 3), 128), cut(y)]).repeat(4, axis=0).repeat(4, axis=1))
    print(f'{len(names)} frames: {same} identical, {shifted} only shifted by {o.shift} px, {pixels} differing pixels in all, {len(exceptions)} exceptions')
    for n in wrong_same:
        print(f'  re-recorded but no different: {n}')
    for n, why in exceptions:
        print(f'  {n}: {why}')
    return 1 if exceptions or wrong_same else 0


if __name__ == '__main__':
    sys.exit(main())
