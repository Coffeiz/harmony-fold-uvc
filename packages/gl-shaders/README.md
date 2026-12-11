# gl-shaders

OpenGL ES 3.0 shader library for the low-latency UVC monitor renderer:
YUY2-to-RGBA conversion, pseudo-HDR and CRT scanline post effects, plus a
shared pass-through vertex shader with aspect-ratio scaling.
面向低延迟 UVC 显示器渲染器的 OpenGL ES 3.0 着色器库：YUY2 转 RGBA、伪 HDR 与
CRT 扫描线后处理，以及带比例缩放的公共直通顶点着色器。

## Shader contracts / 着色器契约

- All shaders start with `#version 300 es`. / 所有着色器以 `#version 300 es` 开头。
- Unified vertex inputs: `layout(location = 0) in vec2 aPos;` and
  `layout(location = 1) in vec2 aTexCoord;`.
  统一顶点输入：`layout(location = 0) in vec2 aPos;` 与
  `layout(location = 1) in vec2 aTexCoord;`。
- `passthrough.vert` scales the fullscreen quad via `uniform vec2 uScale` for
  16:9 / 4:3 / fill-screen modes.
  `passthrough.vert` 通过 `uniform vec2 uScale` 缩放全屏四边形，实现 16:9 / 4:3 /
  铺满切换。

| Shader | Uniforms |
| :-- | :-- |
| `yuy2_to_rgba.frag` | `uYuy2Tex` (half-width `GL_RGBA8` texture packing `Y0,U,Y1,V`; use `GL_NEAREST`), `uFrameWidth`, `uBt709` (BT.601/BT.709 matrix switch). / 半宽 `GL_RGBA8` 纹理（打包 `Y0,U,Y1,V`，建议设为 `GL_NEAREST`）、帧宽、色彩矩阵选择。 |
| `pseudo_hdr.frag` | `uSceneTex`, `uTexelSize`, `uStrength`. / 输入场景、纹素尺寸、强度。 |
| `crt_scanline.frag` | `uSceneTex`, `uResolution`, `uIntensity`. / 输入场景、输出分辨率、强度。 |

## Embedding / 内嵌方式

The `.glsl` files under `shaders/` are the single source of truth. CMake
embeds them at configure time into a generated header, so the renderer links
the shader text with zero runtime file I/O:
`shaders/` 下的 `.glsl` 文件是唯一事实来源。CMake 在配置阶段把它们内嵌进生成的
头文件，渲染器直接链接着色器文本，运行时零文件 I/O：

```cpp
#include <gl_shaders/shader_sources.h>
// gl_shaders::kPassthroughVert, kYuy2ToRgbaFrag, kPseudoHdrFrag, kCrtScanlineFrag
```

## Build & sanity test / 构建与自检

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
单元测试做静态文本检查（版本声明、uniform 与顶点属性契约）。真正的 GLSL 编译在
设备端针对 GL ES 3.0 驱动进行，由后续里程碑的渲染器集成覆盖。
