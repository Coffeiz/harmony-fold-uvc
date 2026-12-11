#version 300 es
// CRT scanline & vignette post effect for retro console mode.
// 复古主机模式的 CRT 扫描线与暗角后处理效果。
// Combined look, all mixed by `uIntensity` (0.0 = off):
//   * horizontal scanlines based on the output pixel row,
//   * subtle aperture-grille vertical modulation,
//   * soft vignette darkening towards the corners.
// 所有效果由 `uIntensity` 统一混合（0.0 = 关闭）：
//   * 基于输出像素行的水平扫描线，
//   * 轻微的荫栅（aperture grille）纵向调制，
//   * 向画面四角渐暗的柔和暗角。

precision highp float;

in vec2 vTexCoord;

uniform sampler2D uSceneTex;  // Source scene. / 输入场景。
uniform vec2 uResolution;     // Output size in pixels. / 输出分辨率（像素）。
uniform float uIntensity;     // 0.0..1.0, 0 disables. / 强度，0 关闭。

out vec4 fragColor;

const float PI = 3.141592653589793;

void main() {
  vec3 color = texture(uSceneTex, vTexCoord).rgb;

  // Scanlines: one dark line per output pixel row.
  // 扫描线：每个输出像素行一条暗线。
  float scanline = 0.72 + 0.28 * (0.5 + 0.5 * cos(vTexCoord.y * uResolution.y * PI));

  // Aperture grille: gentle vertical RGB column modulation.
  // 荫栅：轻缓的纵向 RGB 柱状调制。
  float grille = 0.88 + 0.12 * (0.5 + 0.5 * cos(vTexCoord.x * uResolution.x * 2.0 * PI));

  // Soft vignette. / 柔和暗角。
  float d = length((vTexCoord - 0.5) * vec2(1.15, 1.0));
  float vignette = 1.0 - 0.35 * d * d;

  vec3 crt = color * scanline * grille * vignette;
  fragColor = vec4(mix(color, crt, uIntensity), 1.0);
}
