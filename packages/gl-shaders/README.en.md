# gl-shaders

[中文](README.md)

OpenGL ES 3.0 shader library for the low-latency UVC monitor renderer:
YUY2-to-RGBA conversion, pseudo-HDR and CRT scanline post effects, plus a
shared pass-through vertex shader with aspect-ratio scaling.

## Shader contracts

- All shaders start with `#version 300 es`.
- Unified vertex inputs: `layout(location = 0) in vec2 aPos;` and
  `layout(location = 1) in vec2 aTexCoord;`.
- `passthrough.vert` scales the fullscreen quad via `uniform vec2 uScale` for
  16:9 / 4:3 / fill-screen modes.

| Shader | Uniforms |
| :-- | :-- |
| `yuy2_to_rgba.frag` | `uYuy2Tex` (half-width `GL_RGBA8` texture packing `Y0,U,Y1,V`; use `GL_NEAREST`), `uFrameWidth`, `uBt709` (BT.601/BT.709 matrix switch). |
| `pseudo_hdr.frag` | `uSceneTex`, `uTexelSize`, `uStrength`. |
| `crt_scanline.frag` | `uSceneTex`, `uResolution`, `uIntensity`. |

## Embedding

The `.glsl` files under `shaders/` are the single source of truth. CMake
embeds them at configure time into a generated header, so the renderer links
the shader text with zero runtime file I/O:

```cpp
#include <gl_shaders/shader_sources.h>
// gl_shaders::kPassthroughVert, kYuy2ToRgbaFrag, kPseudoHdrFrag, kCrtScanlineFrag
```

## Build & sanity test

```bash
cmake -S packages/gl-shaders -B build/gl-shaders -DCMAKE_BUILD_TYPE=Release \
      -DGL_SHADERS_BUILD_TESTS=ON
cmake --build build/gl-shaders
ctest --test-dir build/gl-shaders --output-on-failure
```

The unit test performs static-text checks (version pragma, uniform and vertex
attribute contracts). Actual GLSL compilation happens against a GL ES 3.0
driver on the device and is covered by the renderer integration (later
milestones).
