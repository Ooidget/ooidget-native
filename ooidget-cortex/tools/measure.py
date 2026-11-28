# SPDX-License-Identifier: MIT
"""Strict pixel comparison: no spatial tolerance or nearest-neighbour matching."""
import argparse
import json
import struct
import zlib
from pathlib import Path


def read_bgra(path):
    data = path.read_bytes()
    w, h = struct.unpack("<II", data[:8])
    if not w or not h or len(data) != 8 + w * h * 4:
        raise ValueError(f"Invalid BGRA dimensions or length: {path.name}")
    return w, h, data[8:]


def composite(data, page):
    background = [int(page[i:i + 2], 16) for i in (5, 3, 1)]
    return [min(255, data[i + k] + background[k] * (1 - data[i + 3] / 255))
            for i in range(0, len(data), 4) for k in (2, 1, 0)]


def ssim(a, b, w, h):
    """Mean local SSIM, 8x8 nonoverlapping windows, Rec.709 luminance."""
    def luminance(rgb):
        return [0.2126 * rgb[i] + 0.7152 * rgb[i + 1] + 0.0722 * rgb[i + 2]
                for i in range(0, len(rgb), 3)]
    aa, bb = luminance(a), luminance(b)
    scores = []
    for y in range(0, h, 8):
        for x in range(0, w, 8):
            ids = [yy * w + xx for yy in range(y, min(y + 8, h))
                   for xx in range(x, min(x + 8, w))]
            p, q = [aa[i] for i in ids], [bb[i] for i in ids]
            mp, mq = sum(p) / len(p), sum(q) / len(q)
            vp = sum((v - mp) ** 2 for v in p) / len(p)
            vq = sum((v - mq) ** 2 for v in q) / len(q)
            covariance = sum((u - mp) * (v - mq) for u, v in zip(p, q)) / len(p)
            c1, c2 = (0.01 * 255) ** 2, (0.03 * 255) ** 2
            scores.append(((2 * mp * mq + c1) * (2 * covariance + c2)) /
                          ((mp ** 2 + mq ** 2 + c1) * (vp + vq + c2)))
    return sum(scores) / len(scores)


def metrics(a, b, w, h):
    errors = [abs(p - q) for p, q in zip(a, b)]
    return {"mean": sum(errors) / len(errors), "max": max(errors),
            "ssim": ssim(a, b, w, h)}


def png(path, w, h, rgb):
    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))
    rows = b"".join(b"\0" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" +
                     chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def sheet(path, w, h, native, kit):
    """Native | Ooidget | absolute-error heat map, nearest-neighbour 4x."""
    heat = []
    for i in range(0, len(native), 3):
        error = min(255, round(max(abs(native[i + k] - kit[i + k]) for k in range(3)) * 4))
        heat.extend([error, 0, 0])
    rows = []
    for y in range(h):
        row = []
        for image in (native, kit, heat):
            for x in range(w):
                pixel = [round(v) for v in image[(y * w + x) * 3:(y * w + x) * 3 + 3]]
                row.extend(pixel * 4)
        rows.extend(row * 4)
    png(path, w * 12, h * 4, rows)


def measure_case(folder, case, limits, images):
    name = case.stem.removesuffix(".case")
    native_path, kit_path = folder / (name + ".ref.bgra"), folder / (name + ".kit.bgra")
    result = {"id": name, "status": "missing"}
    if not native_path.exists() or not kit_path.exists():
        return result
    w, h, native = read_bgra(native_path)
    kw, kh, kit = read_bgra(kit_path)
    if (w, h) != (kw, kh):
        return {"id": name, "status": "failed", "reason": "dimensions differ"}
    page = json.loads(case.read_text()).get("page", "#f3f3f3")
    a, b = composite(native, page), composite(kit, page)
    values = metrics(a, b, w, h)
    passed = (values["mean"] <= limits["maxMeanAbsoluteError"] and
              values["max"] <= limits["maxAbsoluteError"] and
              values["ssim"] >= limits["minSSIM"])
    result.update(status="pixel-pass" if passed else "failed", pixels=values,
                  geometry="missing", tokens="missing", behavior="missing")
    if images:
        sheet(folder / (name + ".comparison.png"), w, h, a, b)
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("--images", action="store_true")
    args = parser.parse_args()
    thresholds = Path(__file__).parents[1] / "cortex-redmond/thresholds.json"
    limits = json.loads(thresholds.read_text())["pixels"]
    results = [measure_case(args.folder, f, limits, args.images)
               for f in sorted(args.folder.glob("*.case.json"))]
    (args.folder / "measurements.json").write_text(json.dumps(results, indent=2) + "\n")
    # Pixel-pass alone cannot satisfy clinical fidelity.
    passed = sum(r["status"] == "pixel-pass" for r in results)
    print(f"Pixel threshold passes: {passed}/{len(results)}. Complete fidelity remains unverified "
          "(geometry, tokens, behavior and matrix coverage are required).")
    raise SystemExit(1)


if __name__ == "__main__":
    main()
