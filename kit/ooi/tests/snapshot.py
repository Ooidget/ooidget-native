"""Draws roots of ooi's bundle offscreen into PNGs, through the host library's oo_snapshot_png_input (headless: no window).
    python3 -I tests/snapshot.py <bundle> <out folder> <root | all> [--theme light|dark|both] [--scale 2] [--size WxH]
`all` is every ooi_gallery_* page. A root is drawn at its own size unless --size says. The host library is OOIDGET_HOST_LIB, else
the host build's prefix. Fonts: kit/fonts/InterVariable.ttf."""
import ctypes
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FONT = os.path.join(HERE, "..", "..", "fonts", "InterVariable.ttf")

def load_host():
    path = os.environ.get("OOIDGET_HOST_LIB")
    if not path:
        sys.exit("no libooidget_app.so: set OOIDGET_HOST_LIB")
    lib = ctypes.CDLL(path)
    lib.oo_app_new.restype = ctypes.c_void_p
    lib.oo_app_new.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
    lib.oo_app_add_font_face.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p]
    lib.oo_app_last_error.restype = ctypes.c_char_p
    lib.oo_snapshot_png_input.argtypes = [ctypes.c_void_p] + [ctypes.c_char_p] * 4 + [ctypes.c_int, ctypes.c_int, ctypes.c_float, ctypes.c_char_p, ctypes.c_char_p]
    return lib


def option(argv, flag, default):
    if flag not in argv:
        return default
    i = argv.index(flag)
    value = argv[i + 1]
    del argv[i:i + 2]
    return value


def main(argv):
    theme, scale, size = option(argv, "--theme", "both"), float(option(argv, "--scale", "2")), option(argv, "--size", "")
    state, inputs = option(argv, "--state", "{}"), option(argv, "--input", "[]")
    bundle, out, root = argv[0], argv[1], argv[2]
    text = open(bundle, encoding="utf-8").read()
    components = json.loads(text)["components"]
    roots = [n for n in components if n.startswith("ooi_gallery_")] if root == "all" else [root]
    lib = load_host()
    app = lib.oo_app_new(b"ooi", FONT.encode())
    lib.oo_app_add_font_face(app, b"Inter", FONT.encode())
    os.makedirs(out, exist_ok=True)
    for name in roots:
        w, h = (int(v) for v in size.split("x")) if size else components[name]["widget"]["size"]
        for mode in (["light", "dark"] if theme == "both" else [theme]):
            path = os.path.join(out, f"{name}-{mode}.png")
            ok = lib.oo_snapshot_png_input(app, text.encode(), name.encode(), state.encode(), json.dumps([f"Mode/{mode}"]).encode(),
                                           int(w), int(h), scale, inputs.encode(), path.encode())
            if not ok:
                sys.exit(f"{name} {mode}: {lib.oo_app_last_error().decode()}")
            print(path)


if __name__ == "__main__":
    main(sys.argv[1:])
