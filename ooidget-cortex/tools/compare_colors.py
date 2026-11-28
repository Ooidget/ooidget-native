# SPDX-License-Identifier: MIT
"""Compare resolved native brush colours with shared look tokens."""
import argparse
import json
import math
from pathlib import Path


def rgba(value):
    value = value.removeprefix("#")
    if len(value) == 6:
        value += "ff"
    if len(value) != 8:
        raise ValueError("Expected a solid RGBA colour")
    return tuple(int(value[i:i + 2], 16) for i in range(0, 8, 2))


def lab(value, background):
    """sRGB source-over, linear XYZ, CIELAB under the D65 reference white."""
    channels = [((value[i] * value[3] + background[i] * (255 - value[3])) / 255) / 255
                for i in range(3)]
    linear = [v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
              for v in channels]
    r, g, b = linear
    xyz = [(0.4124564 * r + 0.3575761 * g + 0.1804375 * b) / 0.95047,
           0.2126729 * r + 0.7151522 * g + 0.0721750 * b,
           (0.0193339 * r + 0.1191920 * g + 0.9503041 * b) / 1.08883]
    delta = 6 / 29
    f = [v ** (1 / 3) if v > delta ** 3 else v / (3 * delta ** 2) + 4 / 29 for v in xyz]
    return (116 * f[1] - 16, 500 * (f[0] - f[1]), 200 * (f[1] - f[2]))


def difference(native, token, background):
    a, b = rgba(native), rgba(token)
    la, lb = lab(a, rgba(background)), lab(b, rgba(background))
    return {"native": native, "token": token, "rgbaEqual": a == b,
            "deltaE76": math.sqrt(sum((u - v) ** 2 for u, v in zip(la, lb)))}


def bindings(state):
    off, accent = state.get("disabled", False), state.get("accent_kind", False)
    force = state.get("force", "")
    mappings = {}
    if not accent:
        mappings["fill"] = "fillOff" if off else "fillDown" if force == "pressed" else "fillHover" if force == "hover" else "fill"
        mappings["fg"] = "textOff" if off else "text2" if force == "pressed" else "text"
    elif off or force not in ("hover", "pressed"):
        mappings["fill"] = "accentOff" if off else "accent"
        mappings["fg"] = "onAccentOff" if off else "onAccent"
    return mappings


def compare(folder, tokens):
    results = []
    for file in sorted(folder.glob("*.case.json")):
        case = json.loads(file.read_text())
        if case["component"] != "winui_button":
            continue
        name = file.name.removesuffix(".case.json")
        native_tree = folder / (name + ".ref.json")
        if not native_tree.exists():
            continue
        parts = json.loads(native_tree.read_text())
        presenter = next((p for p in parts if p["type"] == "ContentPresenter"), None)
        if not presenter:
            continue
        state = case["state"]
        palette = tokens["winui-dark" if state.get("dark") else "winui-light"]["color"]
        mappings = bindings(state)
        checks = {part: {"tokenName": key, **difference(presenter[part], palette[key]["$value"], case["page"])}
                  for part, key in mappings.items()}
        results.append({"case": name, "checks": checks,
                        "missing": ["stroke-gradient-geometry", "unbound-state-brushes"]})
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    root = Path(__file__).parents[2]
    tokens = json.loads((root / "kit/winui.tokens.json").read_text())
    args.output.write_text(json.dumps(compare(args.folder, tokens), indent=2) + "\n")
