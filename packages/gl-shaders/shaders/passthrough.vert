#version 300 es
// Shared pass-through vertex shader. / 公共直通顶点着色器。
// Vertex inputs are unified across the whole shader library:
//   location 0: aPos      (clip-space quad position / 裁剪空间四边形位置)
//   location 1: aTexCoord (0..1 texture coordinate / 0..1 纹理坐标)
// `uScale` implements 16:9 / 4:3 / fill-screen aspect scaling by shrinking
// the quad in clip space; the app keeps the quad and updates `uScale`.
// `uScale` 通过在裁剪空间收缩四边形实现 16:9 / 4:3 / 铺满的比例切换；
// 应用固定四边形，仅更新 `uScale`。

layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aTexCoord;

uniform vec2 uScale; // Per-axis scale, e.g. (1.0, 0.75) for 4:3-in-16:9 letterbox. / 分轴缩放，如 4:3 放入 16:9 时的 (1.0, 0.75)。

out vec2 vTexCoord;

void main() {
  vTexCoord = aTexCoord;
  gl_Position = vec4(aPos * uScale, 0.0, 1.0);
}
