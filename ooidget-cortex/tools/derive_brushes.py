# SPDX-License-Identifier: MIT
"""Generate elevation brushes from the pinned native theme, rejecting ambiguity."""
import gzip
import json
import re
from pathlib import Path

RESOURCE = re.compile(r"\{(?:StaticResource|ThemeResource) ([^}]+)\}")


def resource(spec, key, theme):
    for scope in (theme, "Default", "Shared"):
        matches = [r["definition"] for r in spec["resources"]
                   if r["key"] == key and r["theme"] == scope]
        if matches:
            if len(matches) != 1:
                raise ValueError(f"Ambiguous native resource: {scope}/{key}")
            return matches[0]
    raise ValueError(f"Missing native resource: {theme}/{key}")


def color(spec, value, theme, seen=()):
    match = RESOURCE.fullmatch(value)
    if match:
        key = match[1]
        if key in seen:
            raise ValueError(f"Cyclic native resource: {key}")
        node = resource(spec, key, theme)
        return color(spec, node.get("value", node.get("attributes", {}).get("Color", "")),
                     theme, (*seen, key))
    if not re.fullmatch(r"#[0-9a-fA-F]{8}", value):
        raise ValueError(f"Unresolved native color: {value}")
    return ("#" + value[3:] + value[1:3]).lower()


def descendants(node, kind):
    if node["type"] == kind:
        yield node
    for child in node.get("children", []):
        yield from descendants(child, kind)


def brush(spec, key, theme):
    node = resource(spec, key, theme)
    attrs = node["attributes"]
    if node["type"] != "LinearGradientBrush" or attrs["MappingMode"] != "Absolute":
        raise ValueError(f"Unsupported native elevation brush: {key}")
    transforms = list(descendants(node, "ScaleTransform"))
    if transforms and (len(transforms) != 1 or transforms[0]["attributes"] != {"CenterY": "0.5", "ScaleY": "-1"}):
        raise ValueError(f"Unsupported native brush transform: {key}")
    return {"resource": key, "start": [float(v) for v in attrs["StartPoint"].split(",")],
            "end": [float(v) for v in attrs["EndPoint"].split(",")],
            "reverseY": bool(transforms),
            "stops": [{"offset": float(stop["attributes"]["Offset"]),
                       "color": color(spec, stop["attributes"]["Color"], theme)}
                      for stop in descendants(node, "GradientStop")]}


def derive(spec):
    return {"sourceSha256": spec["provenance"]["sha256"],
            "backgroundSizing": {
                name: next(c["attributes"]["Value"] for c in resource(spec, key, "Shared")["children"]
                           if c.get("attributes", {}).get("Property") == "BackgroundSizing")
                for name, key in (("control", "DefaultButtonStyle"), ("accent", "AccentButtonStyle"))},
            "themes": {mode: {name: brush(spec, key, theme)
                              for name, key in (("control", "ControlElevationBorderBrush"),
                                                ("accent", "AccentControlElevationBorderBrush"),
                                                ("input", "TextControlElevationBorderBrush"))}
                       for mode, theme in (("light", "Light"), ("dark", "Default"))}}


if __name__ == "__main__":
    root = Path(__file__).parents[1] / "cortex-redmond"
    spec = json.loads(gzip.decompress((root / "native-definition.json.gz").read_bytes()))
    (root / "brushes.json").write_text(json.dumps(derive(spec), indent=2) + "\n")
