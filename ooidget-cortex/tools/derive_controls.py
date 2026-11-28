# SPDX-License-Identifier: MIT
"""Distil named native parts, VSM assignments and motion without raster fitting.

Keep bindings symbolic. Theme resources with multiple lexical declarations are
reported as candidates; choosing one without its template scope is forbidden.
"""
import gzip
import json
from pathlib import Path
from derive_brushes import descendants, resource

STYLES = {
    "button": "DefaultButtonStyle", "button-accent": "AccentButtonStyle",
    "checkbox": "DefaultCheckBoxStyle", "toggle": "DefaultToggleSwitchStyle",
    "textbox": "DefaultTextBoxStyle", "menu": "DefaultMenuFlyoutPresenterStyle",
    "menu-item": "DefaultMenuFlyoutItemStyle",
    "menu-toggle-item": "DefaultToggleMenuFlyoutItemStyle",
}


def assignment(animation):
    attrs = animation.get("attributes", {})
    frames = [child for child in animation.get("children", [])
              if child["type"].endswith("KeyFrame")]
    return {"kind": animation["type"], "target": attrs.get("Storyboard.TargetName"),
            "property": attrs.get("Storyboard.TargetProperty"),
            "parameters": {k: v for k, v in attrs.items() if not k.startswith("Storyboard.")},
            "keyframes": [frame.get("attributes", {}) for frame in frames]}


def control(spec, style):
    definition = resource(spec, style, "Shared")
    parts = {node["attributes"]["Name"]: {"type": node["type"],
             "properties": {k: v for k, v in node["attributes"].items() if k != "Name"}}
             for node in descendants(definition, "ControlTemplate")
             for node in all_nodes(node) if "Name" in node.get("attributes", {})
             and node["type"] not in ("VisualState", "VisualStateGroup")}
    states = {}
    for state in descendants(definition, "VisualState"):
        states[state["attributes"]["Name"]] = {
            "setters": [n.get("attributes", {}) for n in descendants(state, "Setter")],
            "animations": [assignment(n) for n in all_nodes(state)
                           if "Storyboard.TargetName" in n.get("attributes", {})]}
    return {"style": style, "setters": [n.get("attributes", {}) for n in definition.get("children", [])
                                        if n["type"] == "Setter"], "parts": parts, "states": states}


def all_nodes(node):
    yield node
    for child in node.get("children", []):
        yield from all_nodes(child)


def derive(spec):
    return {"sourceSha256": spec["provenance"]["sha256"],
            "controls": {role: control(spec, style) for role, style in STYLES.items()},
            "titlebar": {"status": "requires-owned-nonclient-reference",
                         "reason": "WinUI 1.6 has no public TitleBar control; AppWindow caption is OS chrome."}}


def geometry(spec):
    def numbers(key):
        return [float(v) for v in resource(spec, key, "Shared")["value"].split(",")]
    return {"sourceSha256": spec["provenance"]["sha256"],
            "values": {"check.padding": numbers("CheckBoxPadding"),
                       "check.height": numbers("CheckBoxHeight")[0],
                       "check.stroke": numbers("CheckBoxBorderThickness")[0]}}


if __name__ == "__main__":
    root = Path(__file__).parents[1] / "cortex-redmond"
    spec = json.loads(gzip.decompress((root / "native-definition.json.gz").read_bytes()))
    (root / "controls.json").write_text(json.dumps(derive(spec), indent=2) + "\n")
    (root / "geometry.json").write_text(json.dumps(geometry(spec), indent=2) + "\n")
