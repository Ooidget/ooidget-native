# nanovg (vendored)

The GPU vector renderer under ooidget-ui's d2dshim: on macOS (`../d2dshim_gpu.mm`) NanoVG for the tessellation and
MetalNanoVG for its Metal backend; on Linux (`../d2dshim_gl.cpp`) NanoVG and its own OpenGL ES 3 backend.

- nanovg: https://github.com/memononen/nanovg at ce3bf745eb2d2dbc14a50bf2446783f691ac4353 (zlib licence; nanovg.c,
  nanovg.h, nanovg_gl.h)
- MetalNanoVG: https://github.com/ollix/MetalNanoVG at 7cae041537a509c807dfdcbad0a851220d90b046 (MIT licence)

Changed here (search for "ooidget-ui:"):
- nanovg.c: a path's winding is kept as drawn unless nvgPathWinding sets it (Direct2D's and SVG's non-zero fill: holes
  stay holes), not forced solid.
- nanovg_mtl.m: the shaders compiled from their source at start (nanovg_mtl_shaders.metal, embedded; no offline Metal
  compiler needed); BGRA images (NVG_IMAGE_BGRA: the canvas's bitmaps uploaded as they are); a radial ramp
  (NVG_IMAGE_RADIAL: a multi-stop radial gradient, the ramp sampled by distance from the centre).
- nanovg_mtl.m: 24 flushes in flight with NVG_TRIPLE_BUFFER, not 3 (each layer of a frame flushes: 3 stalled the CPU on the card).
- nanovg_mtl_shaders.metal: that radial ramp (texType 3); nanovg_mtl_shaders.inc is it as a C string (make_shader_inc.py).
- nanovg_gl.h, as the Metal backend: BGRA images (swizzled as they are sampled: OpenGL ES 3 uploads no BGRA), the radial
  ramp, the rounded scissor (nvgScissorRound), sprites (nvgSprites: a tint a vertex, one draw); and NVG_FLIP_Y, drawing
  with the rows top first - framebuffers whose textures are drawn from and read back as the canvas's bitmaps are.
- nanovg_gles3.c (ooidget-ui's own): nanovg_gl.h's OpenGL ES 3 implementation, compiled on its own as C.
