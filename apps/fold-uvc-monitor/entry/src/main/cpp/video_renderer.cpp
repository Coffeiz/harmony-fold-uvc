// EGL + OpenGL ES 3.0 zero-queue video renderer implementation.
// EGL + OpenGL ES 3.0 零队列视频渲染器实现。

#include "video_renderer.h"

#include <algorithm>
#include <chrono>
#include <cstring>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <hilog/log.h>
#include <multimedia/image_framework/image/image_source_native.h>
#include <multimedia/image_framework/image/pixelmap_native.h>
#include <native_window/external_window.h>

#include <gl_shaders/shader_sources.h>

namespace monitor {
namespace {

constexpr unsigned int kLogDomain = 0xFF00;
constexpr const char* kLogTag = "FoldUvcRender";

int64_t NowSteadyNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

GLuint CompileShader(GLenum type, const char* source) {
  const GLuint shader = glCreateShader(type);
  glShaderSource(shader, 1, &source, nullptr);
  glCompileShader(shader);
  GLint ok = 0;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (ok == GL_FALSE) {
    char log_buf[512]{};
    glGetShaderInfoLog(shader, sizeof(log_buf), nullptr, log_buf);
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                 "Shader compile error: %s", log_buf);
    glDeleteShader(shader);
    return 0;
  }
  return shader;
}

GLuint LinkProgram(const char* vert_src, const char* frag_src) {
  const GLuint vs = CompileShader(GL_VERTEX_SHADER, vert_src);
  const GLuint fs = CompileShader(GL_FRAGMENT_SHADER, frag_src);
  if (vs == 0 || fs == 0) {
    if (vs != 0) glDeleteShader(vs);
    if (fs != 0) glDeleteShader(fs);
    return 0;
  }
  const GLuint prog = glCreateProgram();
  glAttachShader(prog, vs);
  glAttachShader(prog, fs);
  glLinkProgram(prog);
  glDeleteShader(vs);
  glDeleteShader(fs);

  GLint ok = 0;
  glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  if (ok == GL_FALSE) {
    char log_buf[512]{};
    glGetProgramInfoLog(prog, sizeof(log_buf), nullptr, log_buf);
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                 "Program link error: %s", log_buf);
    glDeleteProgram(prog);
    return 0;
  }
  return prog;
}

void ComputeAspectScale(uint32_t view_w, uint32_t view_h, AspectMode mode,
                        uint32_t src_w, uint32_t src_h,
                        float* out_sx, float* out_sy) {
  if (view_w == 0 || view_h == 0 || mode == AspectMode::kFillScreen) {
    *out_sx = 1.0f;
    *out_sy = 1.0f;
    return;
  }
  const float view_aspect = static_cast<float>(view_w) / static_cast<float>(view_h);
  float target_aspect = 16.0f / 9.0f;
  if (mode == AspectMode::kRetro4x3) {
    target_aspect = 4.0f / 3.0f;
  } else if (src_w > 0 && src_h > 0) {
    target_aspect = static_cast<float>(src_w) / static_cast<float>(src_h);
  }
  if (view_aspect > target_aspect) {
    *out_sx = target_aspect / view_aspect;
    *out_sy = 1.0f;
  } else {
    *out_sx = 1.0f;
    *out_sy = view_aspect / target_aspect;
  }
}

// Minimal pass-through RGBA fragment shader when post-effects run directly on
// an already-RGBA intermediate texture.
// 当需要对已有 RGBA 纹理直接进行等比直通输出时使用的极简片段着色器。
constexpr const char kCopyRgbaFrag[] = R"GLSL(#version 300 es
precision highp float;
in vec2 vTexCoord;
uniform sampler2D uSceneTex;
out vec4 fragColor;
void main() {
  fragColor = texture(uSceneTex, vTexCoord);
}
)GLSL";

}  // namespace

VideoRenderer::~VideoRenderer() {
  Stop();
}

bool VideoRenderer::Start(OHNativeWindow* window, FrameSlotPool* pool,
                          PipelineControls* controls, PipelineStats* stats) {
  Stop();
  if (window == nullptr || pool == nullptr) {
    return false;
  }
  OH_NativeWindow_NativeObjectReference(window);
  window_ = window;
  pool_ = pool;
  controls_ = controls;
  stats_ = stats;

  running_.store(true, std::memory_order_release);
  thread_ = std::thread(&VideoRenderer::RenderLoop, this);
  return true;
}

void VideoRenderer::OnSurfaceResized(uint32_t width, uint32_t height) {
  surface_width_.store(width, std::memory_order_relaxed);
  surface_height_.store(height, std::memory_order_relaxed);
  NotifyNewFrame();
}

void VideoRenderer::NotifyNewFrame() {
  {
    std::lock_guard<std::mutex> lock(wake_mu_);
    wake_flag_.store(true, std::memory_order_release);
  }
  wake_cv_.notify_one();
}

void VideoRenderer::Stop() {
  const bool was_running = running_.exchange(false, std::memory_order_acq_rel);
  if (was_running || thread_.joinable()) {
    {
      std::lock_guard<std::mutex> lock(wake_mu_);
      wake_flag_.store(true, std::memory_order_release);
    }
    wake_cv_.notify_all();
    if (thread_.joinable()) {
      thread_.join();
    }
  }
  if (window_ != nullptr) {
    OH_NativeWindow_NativeObjectUnreference(window_);
    window_ = nullptr;
  }
}

bool VideoRenderer::InitEgl() {
  EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (display == EGL_NO_DISPLAY || eglInitialize(display, nullptr, nullptr) == EGL_FALSE) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eglInitialize failed");
    return false;
  }

  const EGLint attribs[] = {
      EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
      EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
      EGL_RED_SIZE, 8,
      EGL_GREEN_SIZE, 8,
      EGL_BLUE_SIZE, 8,
      EGL_ALPHA_SIZE, 8,
      EGL_NONE,
  };
  EGLConfig config = nullptr;
  EGLint num_configs = 0;
  if (eglChooseConfig(display, attribs, &config, 1, &num_configs) == EGL_FALSE ||
      num_configs <= 0) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eglChooseConfig failed");
    eglTerminate(display);
    return false;
  }

  const EGLint ctx_attribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, ctx_attribs);
  if (context == EGL_NO_CONTEXT) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eglCreateContext failed");
    eglTerminate(display);
    return false;
  }

  EGLSurface surface = eglCreateWindowSurface(
      display, config, reinterpret_cast<EGLNativeWindowType>(window_), nullptr);
  if (surface == EGL_NO_SURFACE) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eglCreateWindowSurface failed");
    eglDestroyContext(display, context);
    eglTerminate(display);
    return false;
  }

  if (eglMakeCurrent(display, surface, surface, context) == EGL_FALSE) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eglMakeCurrent failed");
    eglDestroySurface(display, surface);
    eglDestroyContext(display, context);
    eglTerminate(display);
    return false;
  }

  // Throttle swaps to the display refresh so presents are vsync-aligned.
  // 将交换节流到屏幕刷新率，保证呈现与 Vsync 对齐。
  eglSwapInterval(display, 1);

  egl_display_ = display;
  egl_context_ = context;
  egl_surface_ = surface;
  return true;
}

void VideoRenderer::DestroyEgl() {
  if (egl_display_ != nullptr) {
    EGLDisplay display = static_cast<EGLDisplay>(egl_display_);
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (egl_surface_ != nullptr) {
      eglDestroySurface(display, static_cast<EGLSurface>(egl_surface_));
      egl_surface_ = nullptr;
    }
    if (egl_context_ != nullptr) {
      eglDestroyContext(display, static_cast<EGLContext>(egl_context_));
      egl_context_ = nullptr;
    }
    eglTerminate(display);
    egl_display_ = nullptr;
  }
}

bool VideoRenderer::InitShaders() {
  prog_yuy2_ = LinkProgram(gl_shaders::kPassthroughVert, gl_shaders::kYuy2ToRgbaFrag);
  prog_hdr_ = LinkProgram(gl_shaders::kPassthroughVert, gl_shaders::kPseudoHdrFrag);
  prog_crt_ = LinkProgram(gl_shaders::kPassthroughVert, gl_shaders::kCrtScanlineFrag);
  if (prog_yuy2_ == 0 || prog_hdr_ == 0 || prog_crt_ == 0) {
    DestroyShaders();
    return false;
  }

  // Interleaved quad: (aPos.xy, aTexCoord.xy). Note Y=0 top-to-bottom flip for
  // camera/capture textures -> vTexCoord.y = 1 - ndc_y.
  // 交错四边形顶点：(aPos.xy, aTexCoord.xy)。采集画面原点在左上角，故纹理 V 翻转。
  static constexpr float kQuadVertices[] = {
      -1.0f, -1.0f, 0.0f, 1.0f,
       1.0f, -1.0f, 1.0f, 1.0f,
      -1.0f,  1.0f, 0.0f, 0.0f,
       1.0f,  1.0f, 1.0f, 0.0f,
  };

  glGenVertexArrays(1, &vao_);
  glGenBuffers(1, &vbo_);
  glBindVertexArray(vao_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVertices), kQuadVertices, GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                        reinterpret_cast<void*>(2 * sizeof(float)));
  glBindVertexArray(0);

  glGenTextures(1, &tex_input_);
  glBindTexture(GL_TEXTURE_2D, tex_input_);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glBindTexture(GL_TEXTURE_2D, 0);

  return true;
}

void VideoRenderer::DestroyShaders() {
  DestroyFbo();
  if (tex_input_ != 0) {
    glDeleteTextures(1, &tex_input_);
    tex_input_ = 0;
  }
  if (vbo_ != 0) {
    glDeleteBuffers(1, &vbo_);
    vbo_ = 0;
  }
  if (vao_ != 0) {
    glDeleteVertexArrays(1, &vao_);
    vao_ = 0;
  }
  if (prog_yuy2_ != 0) {
    glDeleteProgram(prog_yuy2_);
    prog_yuy2_ = 0;
  }
  if (prog_hdr_ != 0) {
    glDeleteProgram(prog_hdr_);
    prog_hdr_ = 0;
  }
  if (prog_crt_ != 0) {
    glDeleteProgram(prog_crt_);
    prog_crt_ = 0;
  }
}

void VideoRenderer::EnsureFbo(uint32_t width, uint32_t height) {
  if (width == 0 || height == 0) {
    return;
  }
  if (fbo_width_ == width && fbo_height_ == height && fbo_[0] != 0) {
    return;
  }
  DestroyFbo();
  glGenFramebuffers(2, fbo_);
  glGenTextures(2, fbo_tex_);
  for (int i = 0; i < 2; ++i) {
    glBindTexture(GL_TEXTURE_2D, fbo_tex_[i]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(width),
                 static_cast<GLsizei>(height), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_[i]);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           fbo_tex_[i], 0);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glBindTexture(GL_TEXTURE_2D, 0);
  fbo_width_ = width;
  fbo_height_ = height;
}

void VideoRenderer::DestroyFbo() {
  if (fbo_[0] != 0 || fbo_[1] != 0) {
    glDeleteFramebuffers(2, fbo_);
    fbo_[0] = fbo_[1] = 0;
  }
  if (fbo_tex_[0] != 0 || fbo_tex_[1] != 0) {
    glDeleteTextures(2, fbo_tex_);
    fbo_tex_[0] = fbo_tex_[1] = 0;
  }
  fbo_width_ = 0;
  fbo_height_ = 0;
}

bool VideoRenderer::DecodeMjpegToTexture(const uint8_t* jpeg, size_t size, uint32_t width,
                                        uint32_t height) {
  if (jpeg == nullptr || size == 0) {
    return false;
  }
  const int64_t decode_start_ns = NowSteadyNs();
  OH_ImageSourceNative* source = nullptr;
  if (OH_ImageSourceNative_CreateFromData(const_cast<uint8_t*>(jpeg), size, &source) !=
          IMAGE_SUCCESS ||
      source == nullptr) {
    return false;
  }
  OH_DecodingOptions* options = nullptr;
  OH_DecodingOptions_Create(&options);
  if (options == nullptr) {
    OH_ImageSourceNative_Release(source);
    return false;
  }
  OH_DecodingOptions_SetPixelFormat(options, PIXEL_FORMAT_RGBA_8888);
  OH_PixelmapNative* pixelmap = nullptr;
  // Force shared-memory pixelmaps: the default AUTO allocator can pick the
  // DMA/hardware JPEG path, which fails on this SoC (JPEGDEC ioctl error) and
  // then costs ~400 ms per frame. Shared memory keeps decoding on the CPU path.
  // 强制共享内存 PixelMap：默认 AUTO 分配器可能选择 DMA/硬件 JPEG 通路，本 SoC
  // 上该通路 ioctl 失败（JPEGDEC 报错）并导致每帧约 400 ms；共享内存保持在
  // CPU 解码路径。
  const Image_ErrorCode decode_rc = OH_ImageSourceNative_CreatePixelmapUsingAllocator(
      source, options, IMAGE_ALLOCATOR_TYPE_SHARE_MEMORY, &pixelmap);
  OH_DecodingOptions_Release(options);
  OH_ImageSourceNative_Release(source);
  static uint64_t diag_attempts = 0;
  static uint64_t diag_fails = 0;
  ++diag_attempts;
  if (decode_rc != IMAGE_SUCCESS || pixelmap == nullptr) {
    ++diag_fails;
    OH_LOG_Print(LOG_APP, LOG_WARN, 0xFF00, "FoldUvcVideo",
                 "mjpeg decode fail rc=%{public}d attempts=%{public}llu fails=%{public}llu",
                 static_cast<int>(decode_rc), static_cast<unsigned long long>(diag_attempts),
                 static_cast<unsigned long long>(diag_fails));
    return false;
  }

  OH_Pixelmap_ImageInfo* info = nullptr;
  OH_PixelmapImageInfo_Create(&info);
  bool ok = false;
  if (info != nullptr && OH_PixelmapNative_GetImageInfo(pixelmap, info) == IMAGE_SUCCESS) {
    uint32_t pm_w = 0;
    uint32_t pm_h = 0;
    uint32_t row_stride = 0;
    OH_PixelmapImageInfo_GetWidth(info, &pm_w);
    OH_PixelmapImageInfo_GetHeight(info, &pm_h);
    OH_PixelmapImageInfo_GetRowStride(info, &row_stride);
    void* pixels = nullptr;
    if (pm_w > 0 && pm_h > 0 && row_stride >= pm_w * 4u &&
        OH_PixelmapNative_AccessPixels(pixelmap, &pixels) == IMAGE_SUCCESS &&
        pixels != nullptr) {
      // Copy into a private ping-pong buffer before the PixelMap is released so
      // a deferred/asynchronous GL upload cannot read memory the decoder has
      // already recycled (which shows up as horizontal band tearing).
      // 在上传前先拷贝到私有双缓冲，避免 GL 异步上传读到解码器已回收的共享
      // 内存（表现为横向条带撕裂）。
      const size_t dst_stride = static_cast<size_t>(pm_w) * 4u;
      const size_t dst_size = dst_stride * pm_h;
      const uint32_t buf_index = upload_buf_index_ ^ 1u;
      std::vector<uint8_t>& dst = upload_buf_[buf_index];
      if (dst.size() != dst_size) {
        dst.resize(dst_size);
      }
      if (row_stride == dst_stride) {
        std::memcpy(dst.data(), pixels, dst_size);
      } else {
        for (uint32_t row = 0; row < pm_h; ++row) {
          std::memcpy(dst.data() + static_cast<size_t>(row) * dst_stride,
                      static_cast<const uint8_t*>(pixels) +
                          static_cast<size_t>(row) * row_stride,
                      dst_stride);
        }
      }
      upload_buf_index_ = buf_index;
      upload_buf_w_ = pm_w;
      upload_buf_h_ = pm_h;

      glActiveTexture(GL_TEXTURE0);
      glBindTexture(GL_TEXTURE_2D, tex_input_);
      glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
      glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
      if (tex_width_ != pm_w || tex_height_ != pm_h) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(pm_w),
                     static_cast<GLsizei>(pm_h), 0, GL_RGBA, GL_UNSIGNED_BYTE, dst.data());
        tex_width_ = pm_w;
        tex_height_ = pm_h;
      } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(pm_w),
                        static_cast<GLsizei>(pm_h), GL_RGBA, GL_UNSIGNED_BYTE, dst.data());
      }
      OH_PixelmapNative_UnaccessPixels(pixelmap);
      ok = true;
    }
  }
  if (info != nullptr) {
    OH_PixelmapImageInfo_Release(info);
  }
  OH_PixelmapNative_Release(pixelmap);
  static uint64_t decode_count = 0;
  ++decode_count;
  if (decode_count % 60 == 1) {
    OH_LOG_Print(LOG_APP, LOG_INFO, 0xFF00, "FoldUvcVideo",
                 "mjpeg decode %{public}llu took %{public}lld us ok=%{public}d "
                 "attempts=%{public}llu fails=%{public}llu",
                 static_cast<unsigned long long>(decode_count),
                 static_cast<long long>((NowSteadyNs() - decode_start_ns) / 1000), ok ? 1 : 0,
                 static_cast<unsigned long long>(diag_attempts),
                 static_cast<unsigned long long>(diag_fails));
  }
  (void)width;
  (void)height;
  return ok;
}

void VideoRenderer::RenderFrame(const FrameHandle& handle, const uint8_t* data) {
  if (handle.width == 0 || handle.height == 0 || data == nullptr) {
    return;
  }

  EGLint egl_w = static_cast<EGLint>(surface_width_.load(std::memory_order_relaxed));
  EGLint egl_h = static_cast<EGLint>(surface_height_.load(std::memory_order_relaxed));
  if (egl_w <= 0 || egl_h <= 0) {
    eglQuerySurface(static_cast<EGLDisplay>(egl_display_),
                    static_cast<EGLSurface>(egl_surface_), EGL_WIDTH, &egl_w);
    eglQuerySurface(static_cast<EGLDisplay>(egl_display_),
                    static_cast<EGLSurface>(egl_surface_), EGL_HEIGHT, &egl_h);
  }
  const uint32_t view_w = egl_w > 0 ? static_cast<uint32_t>(egl_w) : handle.width;
  const uint32_t view_h = egl_h > 0 ? static_cast<uint32_t>(egl_h) : handle.height;

  const float hdr_strength =
      controls_ != nullptr ? controls_->pseudoHdrStrength.load(std::memory_order_relaxed) : 0.0f;
  const float crt_intensity =
      controls_ != nullptr ? controls_->crtScanlineIntensity.load(std::memory_order_relaxed) : 0.0f;
  const bool use_hdr = hdr_strength > 0.01f;
  const bool use_crt = crt_intensity > 0.01f;
  const bool bt709 =
      controls_ != nullptr ? controls_->bt709Matrix.load(std::memory_order_relaxed) : true;
  const AspectMode aspect =
      controls_ != nullptr
          ? static_cast<AspectMode>(controls_->aspectMode.load(std::memory_order_relaxed))
          : AspectMode::kNative16x9;

  float sx = 1.0f;
  float sy = 1.0f;
  ComputeAspectScale(view_w, view_h, aspect, handle.width, handle.height, &sx, &sy);

  glBindVertexArray(vao_);

  if (handle.format == uvc::VideoFormatKind::kUncompressed) {
    // YUY2 packed as half-width GL_RGBA8 with GL_NEAREST.
    // YUY2 以半宽 GL_RGBA8 纹理上传（严格使用 GL_NEAREST）。
    const uint32_t half_w = handle.width / 2u;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_input_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (tex_width_ != half_w || tex_height_ != handle.height) {
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(half_w),
                   static_cast<GLsizei>(handle.height), 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
      tex_width_ = half_w;
      tex_height_ = handle.height;
    } else {
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(half_w),
                      static_cast<GLsizei>(handle.height), GL_RGBA, GL_UNSIGNED_BYTE, data);
    }

    const bool need_offscreen = use_hdr || use_crt;
    if (need_offscreen) {
      EnsureFbo(handle.width, handle.height);
      glBindFramebuffer(GL_FRAMEBUFFER, fbo_[0]);
      glViewport(0, 0, static_cast<GLsizei>(handle.width), static_cast<GLsizei>(handle.height));
    } else {
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      glViewport(0, 0, static_cast<GLsizei>(view_w), static_cast<GLsizei>(view_h));
      glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
      glClear(GL_COLOR_BUFFER_BIT);
    }

    glUseProgram(prog_yuy2_);
    glUniform2f(glGetUniformLocation(prog_yuy2_, "uScale"),
                need_offscreen ? 1.0f : sx, need_offscreen ? -1.0f : sy);
    glUniform1i(glGetUniformLocation(prog_yuy2_, "uYuy2Tex"), 0);
    glUniform1f(glGetUniformLocation(prog_yuy2_, "uFrameWidth"),
                static_cast<float>(handle.width));
    glUniform1i(glGetUniformLocation(prog_yuy2_, "uBt709"), bt709 ? 1 : 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    if (need_offscreen) {
      GLuint current_tex = fbo_tex_[0];
      if (use_hdr) {
        const bool last_pass = !use_crt;
        glBindFramebuffer(GL_FRAMEBUFFER, last_pass ? 0 : fbo_[1]);
        glViewport(0, 0,
                   static_cast<GLsizei>(last_pass ? view_w : handle.width),
                   static_cast<GLsizei>(last_pass ? view_h : handle.height));
        if (last_pass) {
          glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
          glClear(GL_COLOR_BUFFER_BIT);
        }
        glUseProgram(prog_hdr_);
        glBindTexture(GL_TEXTURE_2D, current_tex);
        glUniform2f(glGetUniformLocation(prog_hdr_, "uScale"),
                    last_pass ? sx : 1.0f, last_pass ? sy : -1.0f);
        glUniform1i(glGetUniformLocation(prog_hdr_, "uSceneTex"), 0);
        glUniform2f(glGetUniformLocation(prog_hdr_, "uTexelSize"),
                    1.0f / static_cast<float>(handle.width),
                    1.0f / static_cast<float>(handle.height));
        glUniform1f(glGetUniformLocation(prog_hdr_, "uStrength"), hdr_strength);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        current_tex = fbo_tex_[1];
      }

      if (use_crt) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, static_cast<GLsizei>(view_w), static_cast<GLsizei>(view_h));
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(prog_crt_);
        glBindTexture(GL_TEXTURE_2D, current_tex);
        glUniform2f(glGetUniformLocation(prog_crt_, "uScale"), sx, sy);
        glUniform1i(glGetUniformLocation(prog_crt_, "uSceneTex"), 0);
        glUniform2f(glGetUniformLocation(prog_crt_, "uResolution"),
                    static_cast<float>(view_w), static_cast<float>(view_h));
        glUniform1f(glGetUniformLocation(prog_crt_, "uIntensity"), crt_intensity);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
      }
    }
  } else {
    // MJPEG: decode via OH_ImageSourceNative into RGBA8888, upload the texture
    // and blit it through the post-processing chain with CRT intensity 0
    // (identity) when no effect is enabled.
    // MJPEG：经 OH_ImageSourceNative 解码为 RGBA8888，上传纹理后按后处理链
    // blit（无特效时 CRT 强度 0 即恒等变换）。
    if (!DecodeMjpegToTexture(data, static_cast<size_t>(handle.size), handle.width,
                              handle.height)) {
      // Keep the last successfully presented frame instead of flashing a dark
      // clear on a transient decode failure.
      // 解码偶发失败时保留上一帧，避免黑闪。
      glBindVertexArray(0);
      return;
    } else {
      const bool need_offscreen = use_hdr || use_crt;
      if (need_offscreen) {
        EnsureFbo(handle.width, handle.height);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_[0]);
        glViewport(0, 0, static_cast<GLsizei>(handle.width),
                   static_cast<GLsizei>(handle.height));
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
      } else {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, static_cast<GLsizei>(view_w), static_cast<GLsizei>(view_h));
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
      }
      glUseProgram(prog_crt_);
      glBindTexture(GL_TEXTURE_2D, tex_input_);
      glUniform2f(glGetUniformLocation(prog_crt_, "uScale"),
                  need_offscreen ? 1.0f : sx, need_offscreen ? -1.0f : sy);
      glUniform1i(glGetUniformLocation(prog_crt_, "uSceneTex"), 0);
      glUniform2f(glGetUniformLocation(prog_crt_, "uResolution"),
                  static_cast<float>(need_offscreen ? handle.width : view_w),
                  static_cast<float>(need_offscreen ? handle.height : view_h));
      glUniform1f(glGetUniformLocation(prog_crt_, "uIntensity"), need_offscreen ? 0.0f : crt_intensity);
      glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

      GLuint current_tex = tex_input_;
      if (need_offscreen) {
        if (use_hdr) {
          const bool last_pass = !use_crt;
          glBindFramebuffer(GL_FRAMEBUFFER, last_pass ? 0 : fbo_[1]);
          glViewport(0, 0,
                     static_cast<GLsizei>(last_pass ? view_w : handle.width),
                     static_cast<GLsizei>(last_pass ? view_h : handle.height));
          if (last_pass) {
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
          }
          glUseProgram(prog_hdr_);
          glBindTexture(GL_TEXTURE_2D, fbo_tex_[0]);
          glUniform2f(glGetUniformLocation(prog_hdr_, "uScale"),
                      last_pass ? sx : 1.0f, last_pass ? sy : -1.0f);
          glUniform1i(glGetUniformLocation(prog_hdr_, "uSceneTex"), 0);
          glUniform2f(glGetUniformLocation(prog_hdr_, "uTexelSize"),
                      1.0f / static_cast<float>(handle.width),
                      1.0f / static_cast<float>(handle.height));
          glUniform1f(glGetUniformLocation(prog_hdr_, "uStrength"), hdr_strength);
          glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
          current_tex = fbo_tex_[1];
        }
        if (use_crt) {
          glBindFramebuffer(GL_FRAMEBUFFER, 0);
          glViewport(0, 0, static_cast<GLsizei>(view_w), static_cast<GLsizei>(view_h));
          glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
          glClear(GL_COLOR_BUFFER_BIT);
          glUseProgram(prog_crt_);
          glBindTexture(GL_TEXTURE_2D, current_tex);
          glUniform2f(glGetUniformLocation(prog_crt_, "uScale"), sx, sy);
          glUniform1i(glGetUniformLocation(prog_crt_, "uSceneTex"), 0);
          glUniform2f(glGetUniformLocation(prog_crt_, "uResolution"),
                      static_cast<float>(view_w), static_cast<float>(view_h));
          glUniform1f(glGetUniformLocation(prog_crt_, "uIntensity"), crt_intensity);
          glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
      }
    }
  }

  glBindVertexArray(0);
  eglSwapBuffers(static_cast<EGLDisplay>(egl_display_),
                 static_cast<EGLSurface>(egl_surface_));

  if (stats_ != nullptr) {
    stats_->framesRendered.fetch_add(1, std::memory_order_relaxed);
    if (handle.captureTimeNs > 0) {
      stats_->lastLatencyUs.store((NowSteadyNs() - handle.captureTimeNs) / 1000,
                                  std::memory_order_relaxed);
    }
  }
}

void VideoRenderer::RenderLoop() {
  if (!InitEgl()) {
    return;
  }
  if (!InitShaders()) {
    DestroyEgl();
    return;
  }

  while (running_.load(std::memory_order_acquire)) {
    FrameHandle handle;
    const uint8_t* data = nullptr;
    if (pool_->TryAcquireLatest(&handle, &data)) {
      RenderFrame(handle, data);
      pool_->ReleaseLatest();
      continue;
    }

    // Wait briefly for next frame notification (or 16ms timeout for resize).
    // 短暂等待下一帧唤醒（或 16ms 超时以响应窗口尺寸变化）。
    std::unique_lock<std::mutex> lock(wake_mu_);
    wake_cv_.wait_for(lock, std::chrono::milliseconds(16), [this]() {
      return !running_.load(std::memory_order_relaxed) ||
             wake_flag_.load(std::memory_order_acquire);
    });
    wake_flag_.store(false, std::memory_order_relaxed);
  }

  DestroyShaders();
  DestroyEgl();
}

}  // namespace monitor
