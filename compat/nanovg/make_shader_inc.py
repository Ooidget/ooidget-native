# nanovg_mtl_shaders.inc from nanovg_mtl_shaders.metal: the shader source as a C string (ooidget-ui compiles it at start).
#   python3 make_shader_inc.py      (here, after editing the .metal file)
import os
here = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(here, "nanovg_mtl_shaders.metal")).read()
lines = ['"' + l.replace("\\", "\\\\").replace('"', '\\"') + '\\n"' for l in src.split("\n")]
open(os.path.join(here, "nanovg_mtl_shaders.inc"), "w").write("// Generated from nanovg_mtl_shaders.metal by make_shader_inc.py: edit that, then run this.\n" + "\n".join(lines) + "\n")
