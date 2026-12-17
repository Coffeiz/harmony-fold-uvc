# gl-shaders

[English](README.en.md)

面向低延迟 UVC 显示器渲染器的 OpenGL ES 3.0 着色器库：YUY2 转 RGBA、伪 HDR 与
CRT 扫描线后处理，以及带比例缩放的公共直通顶点着色器。

## 着色器契约

- 所有着色器以 `#version 300 es` 开头。
- 统一顶点输入：`layout(location = 0) in vec2 aPos;` 与
  `layout(location = 1) in vec2 aTexCoord;`。
- `passthrough.vert` 通过 `uniform vec2 uScale` 缩放全屏四边形，实现 16:9 / 4:3 /
  铺满切换。

| 着色器 | 统一变量 |
| :-- | :-- |
| `yuy2_to_rgba.frag` | `uYuy2Tex` 为半宽 `GL_RGBA8` 纹理（打包 `Y0,U,Y1,V`，建议设为 `GL_NEAREST`）、`uFrameWidth` 为帧宽，`uBt709` 选择 BT.601 或 BT.709。 |
| `pseudo_hdr.frag` | `uSceneTex` 输入场景、`uTexelSize` 纹素尺寸、`uStrength` 强度。 |
| `crt_scanline.frag` | `uSceneTex` 输入场景、`uResolution` 输出分辨率、`uIntensity` 强度。 |

## 内嵌方式

`shaders/` 下的 `.glsl` 文件是唯一事实来源。CMake 在配置阶段把它们内嵌进生成的
头文件，渲染器直接链接着色器文本，运行时零文件 I/O：

```cpp
#include <gl_shaders/shader_sources.h>
// gl_shaders::kPassthroughVert, kYuy2ToRgbaFrag, kPseudoHdrFrag, kCrtScanlineFrag
```

## 构建与自检

```bash
cmake -S packages/gl-shaders -B build/gl-shaders -DCMAKE_BUILD_TYPE=Release \
      -DGL_SHADERS_BUILD_TESTS=ON
cmake --build build/gl-shaders
ctest --test-dir build/gl-shaders --output-on-failure
```

单元测试做静态文本检查（版本声明、uniform 与顶点属性契约）。真正的 GLSL 编译在
设备端针对 GL ES 3.0 驱动进行，由后续里程碑的渲染器集成覆盖。
