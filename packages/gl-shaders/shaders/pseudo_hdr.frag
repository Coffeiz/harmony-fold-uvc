#version 300 es
// Pseudo-HDR enhancement for OLED panels. / 面向 OLED 的伪 HDR 增强。
// Two-stage enhancement:
//   1. Local contrast: unsharp-mask style boost against a 4-tap neighborhood
//      average, which makes highlights pop without global dimming.
//   2. S-curve filmic tone response (smoothstep) mixed by strength.
// `uStrength` 0.0 disables the effect entirely; 0.4~0.7 is a good default.
// 两级增强：
//   1. 局部对比度：相对 4 邻域均值做锐化提升，使高光更透亮且不压暗整体。
//   2. 混合比例可调的 S 曲线（smoothstep）胶片级色调响应。
// `uStrength` 为 0.0 时完全关闭效果；0.4~0.7 是较好的默认值。

precision highp float;

in vec2 vTexCoord;

uniform sampler2D uSceneTex;  // Source scene (previous pass result). / 输入场景（上一趟结果）。
uniform vec2 uTexelSize;      // 1.0 / source resolution. / 源分辨率倒数。
uniform float uStrength;      // 0.0..1.0, 0 disables. / 强度，0 关闭。

out vec4 fragColor;

vec3 sampleScene(vec2 uv) {
  return texture(uSceneTex, uv).rgb;
}

void main() {
  vec3 color = sampleScene(vTexCoord);

  // 4-neighborhood average. / 4 邻域均值。
  vec3 blur = (
      sampleScene(vTexCoord + vec2(uTexelSize.x, 0.0)) +
      sampleScene(vTexCoord - vec2(uTexelSize.x, 0.0)) +
      sampleScene(vTexCoord + vec2(0.0, uTexelSize.y)) +
      sampleScene(vTexCoord - vec2(0.0, uTexelSize.y))) * 0.25;

  // Local contrast boost. / 局部对比度增强。
  vec3 local = clamp(color + (color - blur) * uStrength * 1.5, 0.0, 1.0);

  // S-curve tone response. / S 曲线色调响应。
  vec3 s = local * local * (3.0 - 2.0 * local);
  vec3 enhanced = mix(local, s, uStrength);

  fragColor = vec4(enhanced, 1.0);
}
