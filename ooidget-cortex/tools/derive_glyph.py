# SPDX-License-Identifier: MIT
"""Extract the MIT AnimatedAccept shape; never trace proprietary font outlines."""
import gzip
import hashlib
import json
import re
from pathlib import Path
from derive_brushes import resource
from derive_controls import control

COMMIT = "ef54062a8f9b5dbf4d3d37ad9356977f5e0e9346"
SOURCE = "controls/dev/AnimatedIcon/AnimatedVisuals/AnimatedAcceptVisualSource.cpp"
NUMBER = r"(-?\d+(?:\.\d+)?)F"


def body(source, name):
    match = re.search(re.escape(name) + r"\(\)(?: const)?\n    \{", source)
    if not match: raise ValueError(f"Missing generated function: {name}")
    start = match.start()
    end = source.index("\n    }", start)
    return source[start:end]


def points(source, name):
    result = re.findall(r"sink->(?:BeginFigure|AddLine)\(\{ " + NUMBER + r", " + NUMBER + r" \}", body(source, name))
    if len(result) not in (2, 3):
        raise ValueError(f"Unsupported geometry: {name}")
    return [[float(x), float(y)] for x, y in result]


def derive(data, definition):
    source = data.decode()
    shape = body(source, "SpriteShape_11")
    transform = re.search(r"CreateSpriteShape\(PathGeometry_11\(\), \{ ([^}]+) \}", shape)
    child = re.search(r"result.TransformMatrix\(\{ ([^}]+) \}", body(source, "ContainerVisual_35"))
    parent = re.search(r"result.TransformMatrix\(\{ ([^}]+) \}", body(source, "ContainerVisual_34"))
    viewport = re.search(r"return \{ " + NUMBER + r", " + NUMBER + r" \};", body(source, "Size"))
    stroke = re.search(r"StrokeThickness\(" + NUMBER + r"\)", shape)
    if not all((transform, parent, child, viewport, stroke)):
        raise ValueError("Unsupported AnimatedAccept structure")
    def values(text): return [float(v.strip().removesuffix("F")) for v in text.split(',')]
    check = control(definition, "DefaultCheckBoxStyle")
    margin = values(check["parts"]["CheckGlyph"]["properties"]["Margin"])
    mixed = next(s["Value"] for s in check["states"]["IndeterminateNormal"]["setters"]
                 if s["Target"] == "CheckGlyph.Margin")
    return {"source": f"https://github.com/microsoft/microsoft-ui-xaml/blob/{COMMIT}/{SOURCE}",
            "license": "MIT", "sha256": hashlib.sha256(data).hexdigest(),
            "nativeDefinitionSha256": definition["provenance"]["sha256"],
            "status": "derived-not-certified-against-cached-runtime",
            "normal": points(source, "Geometry_1"), "pressed": points(source, "Geometry_2"),
            "mixed": points(source, "Geometry_0"), "transform": values(transform[1]),
            "parentTransform": values(parent[1]), "childTransform": values(child[1]),
            "margin": margin, "mixedMargin": values(mixed), "viewport": [float(v) for v in viewport.groups()],
            "strokeWidth": float(stroke[1]), "lineCap": "round", "lineJoin": "round",
            "glyphSize": float(resource(definition, "CheckBoxSize", "Shared")["value"])}


if __name__ == "__main__":
    root = Path(__file__).parents[1] / "cortex-redmond"
    data = gzip.decompress((root / "AnimatedAcceptVisualSource.cpp.gz").read_bytes())
    definition = json.loads(gzip.decompress((root / "native-definition.json.gz").read_bytes()))
    (root / "glyph.json").write_text(json.dumps(derive(data, definition), indent=2) + "\n")
