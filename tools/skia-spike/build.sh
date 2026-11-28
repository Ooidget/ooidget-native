#!/usr/bin/env bash
# The spike, built: Skia's CPU raster natively (MSVC, /MD as Ooidget's), CanvasKit (Emscripten 4.0.7, CPU only) - both
# from the one checkout at SKIA (chrome/m157) - then native.cpp, the recorded calls, and native's pixels.
#   SKIA=/path/to/skia bash build.sh [native|svg|canvaskit|spike|all]
set -euo pipefail
SKIA=${SKIA:?set SKIA to the Skia checkout, e.g. SKIA=/path/to/skia}
HERE=$(cd "$(dirname "$0")" && pwd)
OUT="$HERE/out"; mkdir -p "$OUT"
what=${1:-all}
# (Windows: clang-cl, /MD as Ooidget's - Skia's raster is tuned for clang, MSVC's built a knob's frames ~3x slower;
# LLVM at C:/Program Files/LLVM. macOS: clang's defaults - SKIA=~/dev/skia bash build.sh svg)
CFLAGS='clang_win="C:/Program Files/LLVM" extra_cflags=["/MD"]'
[[ $(uname) == Darwin ]] && CFLAGS='extra_cflags=[]'

if [[ $what == native || $what == all ]]; then
  cd "$SKIA"
  bin/gn gen out/native --args='is_official_build=false is_debug=false is_component_build=false
    skia_enable_ganesh=false skia_enable_graphite=false skia_use_gl=false skia_use_vulkan=false skia_use_dawn=false
    skia_enable_pdf=false skia_enable_svg=false skia_enable_skottie=false skia_enable_skshaper=false skia_enable_skparagraph=false
    skia_use_icu=false skia_use_harfbuzz=false skia_use_expat=false skia_use_libwebp_decode=false skia_use_libwebp_encode=false
    skia_use_libjpeg_turbo_decode=false skia_use_libjpeg_turbo_encode=false skia_use_dng_sdk=false skia_use_piex=false
    skia_enable_tools=false '"$CFLAGS"
  third_party/ninja/ninja -C out/native skia
fi

if [[ $what == svg ]]; then   # (with its SVG module: SVG layers as the browser draws them - SvgSkia.h, out/svg)
  cd "$SKIA"
  bin/gn gen out/svg --args='is_official_build=false is_debug=false is_component_build=false
    skia_enable_ganesh=false skia_enable_graphite=false skia_use_gl=false skia_use_vulkan=false skia_use_dawn=false
    skia_enable_pdf=false skia_enable_svg=true skia_use_expat=true skia_enable_skottie=false skia_enable_skshaper=true skia_enable_skparagraph=false
    skia_use_icu=false skia_use_harfbuzz=false skia_use_libwebp_decode=false skia_use_libwebp_encode=false
    skia_use_libjpeg_turbo_decode=false skia_use_libjpeg_turbo_encode=false skia_use_dng_sdk=false skia_use_piex=false
    skia_enable_tools=false '"$CFLAGS"
  third_party/ninja/ninja -C out/svg skia svg skshaper skunicode skresources expat
fi

if [[ $what == canvaskit || $what == all ]]; then
  cd "$SKIA/third_party/externals/emsdk"
  source ./emsdk_env.sh >/dev/null
  cd "$SKIA/modules/canvaskit"
  # (CPU only: no WebGL, no WebGPU - the raster pipeline natively and here alike)
  ./compile.sh cpu no_font no_embedded_font no_skottie no_pathops no_matrix no_paragraph
  mkdir -p "$OUT/canvaskit" && cp "$SKIA/out/canvaskit_wasm/canvaskit.js" "$SKIA/out/canvaskit_wasm/canvaskit.wasm" "$OUT/canvaskit/"
fi

if [[ $what == spike || $what == all ]]; then
  JSON_INC=${JSON_INC:?set JSON_INC to the nlohmann_json single_include folder}
  cd "$OUT"
  cmd //c "$(cygpath -w "$HERE/native.bat")" "$(cygpath -w "$SKIA")" "$(cygpath -w "$JSON_INC")" "$(cygpath -w "$OUT")"
  node "$HERE/record.mjs" "$OUT/calls.json" "${CASES:?set CASES to the painter cases module}"
  ./native.exe "$OUT/calls.json" "$OUT"
fi
