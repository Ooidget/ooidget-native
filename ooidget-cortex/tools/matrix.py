# SPDX-License-Identifier: MIT
"""Enumerate required coverage. Non-applicable combinations need explicit reasons."""
import json
from pathlib import Path

ROLES = ["checkbox", "radio", "toggle", "button-default", "button-accent",
         "button-disabled", "textbox", "combo", "slider", "menu", "context-menu",
         "list-item", "tabs", "progress", "tooltip", "titlebar",
         "caption-buttons", "scrollbar"]


def full_cases():
    for role in ROLES:
        for state in ["normal", "hover", "pressed", "focused", "disabled", "checked"]:
            for theme in ["Light", "Dark"]:
                for scale in [1, 1.5, 2]:
                    yield {"id": f"{role}.{state}.{theme}.{scale:g}",
                           "role": role, "state": state, "theme": theme,
                           "scale": scale, "status": "missing"}


def round3_cases():
    """Explicit variants retain checked hover/press and accent coverage."""
    variants = [
        ("button-default", "winui_button", 120, 40, {"label": "Button"}),
        ("button-accent", "winui_button", 120, 40, {"label": "Accent", "accent_kind": True}),
        ("checkbox", "winui_check", 160, 32, {"checked": False}),
        ("checkbox-checked", "winui_check", 160, 32, {"checked": True}),
        ("toggle", "winui_toggle", 154, 40, {"checked": False, "label": "Off"}),
        ("toggle-checked", "winui_toggle", 154, 40, {"checked": True, "label": "On"}),
        ("textbox", "winui_textbox", 240, 40, {"text": "Hello"}),
        ("menu", "winui_menu", 280, 160, {"hot": -1, "items": [
            {"id": "open", "label": "Open"}, {"id": "save", "label": "Save"},
            {"id": "wrap", "label": "Word wrap", "checked": True},
            {"id": "disabled", "label": "Disabled", "disabled": True}]}),
        ("titlebar", "winui_titlebar", 480, 32, {"title": "Reference", "hot": 2}),
    ]
    for role, component, width, height, base in variants:
        for state in ("normal", "hover", "pressed", "focused", "disabled"):
            for theme in ("Light", "Dark"):
                for scale in (1, 1.5):
                    coordinate = f"{role}.{state}.{theme}.{scale:g}"
                    props = dict(base, dark=theme == "Dark")
                    if role == "menu" and state in ("hover", "pressed", "focused"): props["hot"] = 0
                    if state == "disabled": props["disabled"] = True
                    elif state == "focused": props["focused"] = True
                    elif state != "normal": props["force"] = state
                    yield {"id": coordinate, "role": role, "state": state,
                           "theme": theme, "scale": scale, "status": "missing",
                           "component": component, "w": width, "h": height, "input": props}


def cases(profile="full"):
    if profile == "full": return full_cases()
    if profile == "round3": return round3_cases()
    raise ValueError(f"Unknown fidelity profile: {profile}")


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--profile", choices=("full", "round3"), default="full")
    args = parser.parse_args()
    args.output.write_text(json.dumps(list(cases(args.profile)), indent=2) + "\n")
