# SPDX-License-Identifier: MIT
"""Check existing shared-kit geometry against native definitions, no copied numbers."""
import json
import gzip
from pathlib import Path

BINDINGS = {
    "winui.radius.control": "ControlCornerRadius",
    "winui.radius.overlay": "OverlayCornerRadius",
    "winui.pad.button": "ButtonPadding",
    "winui.pad.textbox": "TextControlThemePadding",
    "winui.type.body": "ControlContentThemeFontSize",
    "winui.dialog.minWidth": "ContentDialogMinWidth",
    "winui.dialog.maxWidth": "ContentDialogMaxWidth",
}


def check(spec, tokens):
    results = []
    for name, key in BINDINGS.items():
        candidates = [r["definition"].get("value") for r in spec["resources"]
                      if r["key"] == key and r["theme"] in ("Default", "Shared")]
        if len(candidates) != 1:
            raise ValueError(f"Ambiguous or missing native resource: {key}")
        native = [float(v) for v in candidates[0].split(",")]
        actual = tokens
        for part in name.split("."):
            actual = actual[part]
        value = actual["$value"]
        expected = native if isinstance(value, list) else native[0]
        if not isinstance(value, list) and len(set(native)) != 1:
            raise ValueError(f"Cannot collapse nonuniform native resource: {key}")
        results.append({"token": name, "resource": key, "native": expected,
                        "ooidget": value, "equal": expected == value})
    return results


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path)
    parser.add_argument("--generate", action="store_true")
    args = parser.parse_args()
    root = Path(__file__).parents[1]
    spec = json.loads(gzip.decompress((root / "cortex-redmond/native-definition.json.gz").read_bytes()))
    tokens = json.loads((root.parent / "kit/winui.tokens.json").read_text())
    result = check(spec, tokens)
    if args.generate:
        derived = {r["token"].removeprefix("winui."): r["native"] for r in result}
        (root / "cortex-redmond/metrics.json").write_text(
            json.dumps({"sourceSha256": spec["provenance"]["sha256"], "values": derived}, indent=2) + "\n")
    text = json.dumps(result, indent=2) + "\n"
    if args.output:
        args.output.write_text(text)
    else:
        print(text, end="")
    raise SystemExit(0 if all(r["equal"] for r in result) else 1)
