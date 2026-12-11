#version 300 es
// YUY2 (Y0 U Y1 V) to RGBA conversion. / YUY2（Y0 U Y1 V）转 RGBA。
// Input texture layout: the raw YUY2 byte stream is uploaded as a GL_RGBA8
// texture whose width is HALF the frame width; each texel packs two pixels:
//   R = Y0, G = U, B = Y1, A = V
// Even output pixels use Y0 (texel R), odd output pixels use Y1 (texel B);
// both share the same U/V pair. `uFrameWidth` decides the even/odd parity.
// 输入纹理布局：原始 YUY2 字节流以 GL_RGBA8 纹理上传，纹理宽度为帧宽的一半；
// 每个纹素打包两个像素：R = Y0、G = U、B = Y1、A = V。偶数输出像素取 Y0（纹素
// R），奇数输出像素取 Y1（纹素 B），共享同一组 U/V。`uFrameWidth` 决定奇偶。

precision highp float;

in vec2 vTexCoord;

uniform sampler2D uYuy2Tex;  // Half-width RGBA8 texture. / 半宽 RGBA8 纹理。
uniform float uFrameWidth;   // Output frame width in pixels. / 输出帧宽（像素）。
uniform bool uBt709;         // true = BT.709, false = BT.601. / 色彩矩阵选择。

out vec4 fragColor;

// Full-range YUV to RGB per BT.601. / BT.601 全量程 YUV 转 RGB。
vec3 yuvToRgb601(float y, vec2 uv) {
  return vec3(
      y + 1.402 * uv.y,
      y - 0.344136 * uv.x - 0.714136 * uv.y,
      y + 1.772 * uv.x);
}

// Full-range YUV to RGB per BT.709. / BT.709 全量程 YUV 转 RGB。
vec3 yuvToRgb709(float y, vec2 uv) {
  return vec3(
      y + 1.5748 * uv.y,
      y - 0.1873 * uv.x - 0.4681 * uv.y,
      y + 1.8556 * uv.x);
}

void main() {
  // Fetch the packed texel by integer coordinate to avoid linear filtering
  // across Y0/Y1 pairs (hosts should also bind uYuy2Tex with GL_NEAREST).
  // 按整数纹素坐标读取打包纹素，避免线性插值混叠 Y0/Y1（宿主侧也建议将
  // uYuy2Tex 设为 GL_NEAREST）。
  ivec2 texSize = textureSize(uYuy2Tex, 0);
  int maxX = max(int(uFrameWidth) - 1, 0);
  int px = clamp(int(floor(vTexCoord.x * uFrameWidth)), 0, maxX);
  int py = clamp(int(floor(vTexCoord.y * float(texSize.y))), 0, max(texSize.y - 1, 0));
  vec4 yuyv = texelFetch(uYuy2Tex, ivec2(px >> 1, py), 0);
  float y = (px & 1) == 0 ? yuyv.r : yuyv.b;
  vec2 uv = vec2(yuyv.g - 0.5, yuyv.a - 0.5);

  vec3 rgb = uBt709 ? yuvToRgb709(y, uv) : yuvToRgb601(y, uv);
  fragColor = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
