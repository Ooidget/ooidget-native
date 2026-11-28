# SPDX-License-Identifier: MIT
"""Join owned-process runtime part trees to the pinned symbolic definitions."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path

COMPONENTS = {"winui_button": "button", "winui_check": "checkbox",
              "winui_radio": "radio", "winui_toggle": "toggle",
              "winui_textbox": "textbox", "winui_combo": "combo",
              "winui_slider": "slider", "winui_scroll": "scrollbar",
              "winui_list": "list-item", "winui_tooltip": "tooltip",
              "winui_progress_bar": "progress", "winui_infobar": "infobar"}


def join(folder, spec):
    output = []
    for case_file in sorted(folder.glob("*.case.json")):
        name = case_file.name.removesuffix(".case.json")
        tree = folder / (name + ".ref.json")
        provenance = folder / (name + ".provenance.json")
        if not tree.exists() or not provenance.exists():
            continue
        origin = json.loads(provenance.read_text())
        # Legacy captures have no executable/runtime/content signature.
        if "signature" not in origin or not origin.get("visualStateVerified"):
            continue
        content = case_file.read_text(encoding="utf-8-sig")
        expected = hashlib.sha256((origin["referenceExecutableSha256"] +
                                   origin["nativeRuntimeSha256"] + content).encode()).hexdigest().upper()
        if origin["signature"] != expected:
            raise ValueError(f"Stale native capture: {name}")
        case = json.loads(content)
        role = COMPONENTS.get(case["component"])
        if not role:
            raise ValueError(f"Unmapped native runtime component: {case['component']}")
        parts = json.loads(tree.read_text())
        output.append({
            "case": name, "role": role, "input": case["state"],
            "sourceSha256": spec["provenance"]["sha256"],
            "provenance": origin, "structure": parts,
            "missing": ["glyph-ink-bounds", "resolved-token-bindings",
                        "behavior-conformance", "full-composition-tree"],
            "focusEvidence": "visual-state-only" if case["state"].get("focused") else "not-requested",
            "status": "captured-not-certified",
        })
    return output


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    spec_path = Path(__file__).parents[1] / "cortex-redmond/native-definition.json.gz"
    spec = json.loads(gzip.decompress(spec_path.read_bytes()))
    data = {"format": "org.ooidget.cortex.native-runtime/0.1",
            "cases": join(args.folder, spec)}
    args.output.write_bytes(gzip.compress((json.dumps(data, indent=2) + "\n").encode(), mtime=0))


if __name__ == "__main__":
    main()
