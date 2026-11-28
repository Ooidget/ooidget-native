# SPDX-License-Identifier: MIT
"""Lossless symbolic WinUI theme extraction. No native values are guessed."""
import argparse
import hashlib
import gzip
import json
import re
import xml.etree.ElementTree as ET
from pathlib import Path

XAML = "{http://schemas.microsoft.com/winfx/2006/xaml}"
ROLES = {
    "checkbox": "CheckBox", "radio": "RadioButton", "toggle": "ToggleSwitch",
    "button": "Button", "textbox": "TextBox", "combo": "ComboBox",
    "slider": "Slider", "menu": "MenuFlyoutPresenter",
    "context-menu": "MenuFlyoutPresenter", "menu-item": "MenuFlyoutItem",
    "menu-toggle-item": "ToggleMenuFlyoutItem", "list-item": "ListViewItem",
    "tabs": "TabView", "progress": "ProgressBar", "tooltip": "ToolTip",
    "scrollbar": "ScrollBar", "dialog": "ContentDialog",
    "infobar": "InfoBar", "teaching-tip": "TeachingTip",
    "command-bar": "CommandBar", "navigation": "NavigationView",
}
REF = re.compile(r"\{(?:ThemeResource|StaticResource)\s+([^}]+)\}")


def local(name):
    return name.rsplit("}", 1)[-1]


def tree(element):
    result = {"type": local(element.tag)}
    if element.attrib:
        result["attributes"] = {local(k): v for k, v in sorted(element.attrib.items())}
    if element.text and element.text.strip():
        result["value"] = element.text.strip()
    if len(element):
        result["children"] = [tree(child) for child in element]
    return result


def references(value):
    found = set(REF.findall(json.dumps(value)))
    def visit(node):
        if node.get("attributes", {}).get("ResourceKey"):
            found.add(node["attributes"]["ResourceKey"])
        for child in node.get("children", []):
            visit(child)
    for node in value if isinstance(value, list) else [value]:
        if isinstance(node, dict):
            visit(node.get("definition", node))
    return found


def resources(root):
    """Retain theme and lexical scope: identical keys can be template-local."""
    found = []
    def visit(element, scope, theme):
        key = element.get(XAML + "Key")
        if local(element.tag) == "ResourceDictionary" and key:
            theme = key
        if key and local(element.tag) != "ResourceDictionary":
            found.append({"key": key, "theme": theme, "scope": scope,
                          "definition": tree(element)})
        for index, child in enumerate(element):
            visit(child, scope + "/" + local(element.tag) + ":" + str(index), theme)
    visit(root, "", "Shared")
    return found


def style_definitions(root, target):
    styles = [node for node in root.iter()
              if local(node.tag) == "Style"
              and node.get("TargetType", "").split(":")[-1] == target]
    return [tree(node) for node in styles]


def dependency_closure(definitions, indexed):
    wanted = references(definitions)
    selected = []
    # Include all scoped candidates. A resolver must use lexical scope before
    # Shared/Default/Light/HighContrast fallback; flattening loses meaning.
    while True:
        additions = [r for r in indexed if r["key"] in wanted and r not in selected]
        if not additions:
            break
        selected.extend(additions)
        wanted.update(references(additions))
    return selected, wanted


def extract(path, package):
    data = path.read_bytes()
    root = ET.fromstring(data)
    indexed = resources(root)
    controls = {}
    for role, target in ROLES.items():
        definitions = style_definitions(root, target)
        selected, wanted = dependency_closure(definitions, indexed)
        controls[role] = {
            "nativeType": target, "status": "symbolic" if definitions else "missing",
            "styles": definitions, "resourceKeys": sorted({r["key"] for r in selected}),
            "unresolved": sorted(wanted - {r["key"] for r in selected}),
            "runtime": "not-measured",
        }
    return {
        "format": "org.ooidget.cortex.native-definition/0.1",
        "provenance": {
            "toolkit": "Microsoft.UI.Xaml", "package": package,
            "file": "Microsoft.WinUI/Themes/generic.xaml",
            "sha256": hashlib.sha256(data).hexdigest(),
            "source": "https://github.com/microsoft/microsoft-ui-xaml",
            "license": "MIT", "units": "DIP", "colors": "XAML ARGB",
        },
        "controls": controls,
        "resources": [r for r in indexed if any(r["key"] in c["resourceKeys"] for c in controls.values())],
        "unsupported": {
            "titlebar": "OS non-client rendering; not a XAML control template",
            "caption-buttons": "OS non-client rendering; requires owned HWND capture",
            "mica": "DWM system effect; no synthetic fallback accepted as equivalence",
        },
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("xaml", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--package", required=True)
    args = parser.parse_args()
    result = extract(args.xaml, args.package)
    encoded = (json.dumps(result, indent=2) + "\n").encode("utf-8")
    args.output.write_bytes(gzip.compress(encoded, mtime=0) if args.output.suffix == ".gz" else encoded)


if __name__ == "__main__":
    main()
