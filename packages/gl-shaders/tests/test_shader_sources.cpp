// Sanity checks for the generated shader sources. These are static-text
// assertions only; real GLSL compilation requires a GL ES 3.0 driver/context
// and is performed on-device by the renderer (later milestones).
// 生成着色器源自检。仅为静态文本断言；真正的 GLSL 编译需要 GL ES 3.0 驱动/上下
// 文，由后续里程碑的渲染器在真机上完成。

#include <cstdio>
#include <cstring>

#include <gl_shaders/shader_sources.h>

namespace {

int g_failures = 0;

void CheckTrue(bool ok, const char* what) {
  if (!ok) {
    ++g_failures;
    std::printf("    FAIL: %s\n", what);
  }
}

bool StartsWithVersion300Es(const char* source) {
  return std::strncmp(source, "#version 300 es", 15) == 0;
}

}  // namespace

int main() {
  // Every shader targets GLSL ES 3.0. / 所有着色器以 GLSL ES 3.0 开头。
  CheckTrue(StartsWithVersion300Es(gl_shaders::kPassthroughVert),
            "passthrough.vert starts with #version 300 es");
  CheckTrue(StartsWithVersion300Es(gl_shaders::kYuy2ToRgbaFrag),
            "yuy2_to_rgba.frag starts with #version 300 es");
  CheckTrue(StartsWithVersion300Es(gl_shaders::kPseudoHdrFrag),
            "pseudo_hdr.frag starts with #version 300 es");
  CheckTrue(StartsWithVersion300Es(gl_shaders::kCrtScanlineFrag),
            "crt_scanline.frag starts with #version 300 es");

  // Unified vertex inputs. / 统一顶点输入。
  CheckTrue(std::strstr(gl_shaders::kPassthroughVert, "layout(location = 0) in vec2 aPos;") !=
                nullptr,
            "passthrough.vert declares aPos at location 0");
  CheckTrue(std::strstr(gl_shaders::kPassthroughVert, "layout(location = 1) in vec2 aTexCoord;") !=
                nullptr,
            "passthrough.vert declares aTexCoord at location 1");
  CheckTrue(std::strstr(gl_shaders::kPassthroughVert, "uniform vec2 uScale;") != nullptr,
            "passthrough.vert declares uScale");

  // YUY2 conversion contract. / YUY2 转换契约。
  CheckTrue(std::strstr(gl_shaders::kYuy2ToRgbaFrag, "uniform sampler2D uYuy2Tex;") != nullptr,
            "yuy2_to_rgba.frag declares uYuy2Tex");
  CheckTrue(std::strstr(gl_shaders::kYuy2ToRgbaFrag, "uniform float uFrameWidth;") != nullptr,
            "yuy2_to_rgba.frag declares uFrameWidth");
  CheckTrue(std::strstr(gl_shaders::kYuy2ToRgbaFrag, "uniform bool uBt709;") != nullptr,
            "yuy2_to_rgba.frag declares uBt709");
  CheckTrue(std::strstr(gl_shaders::kYuy2ToRgbaFrag, "yuvToRgb601") != nullptr,
            "yuy2_to_rgba.frag has BT.601 path");
  CheckTrue(std::strstr(gl_shaders::kYuy2ToRgbaFrag, "yuvToRgb709") != nullptr,
            "yuy2_to_rgba.frag has BT.709 path");

  // Post-effect uniforms. / 后处理 uniform。
  CheckTrue(std::strstr(gl_shaders::kPseudoHdrFrag, "uniform float uStrength;") != nullptr,
            "pseudo_hdr.frag declares uStrength");
  CheckTrue(std::strstr(gl_shaders::kCrtScanlineFrag, "uniform vec2 uResolution;") != nullptr,
            "crt_scanline.frag declares uResolution");
  CheckTrue(std::strstr(gl_shaders::kCrtScanlineFrag, "uniform float uIntensity;") != nullptr,
            "crt_scanline.frag declares uIntensity");

  std::printf("gl_shader_tests: %d failed\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}
