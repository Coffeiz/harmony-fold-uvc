// EGL + OpenGL ES 3.0 zero-queue video renderer targeting OHNativeWindow.
// 面向 OHNativeWindow 的 EGL + OpenGL ES 3.0 零队列视频渲染器。

#ifndef FOLD_UVC_MONITOR_VIDEO_RENDERER_H_
#define FOLD_UVC_MONITOR_VIDEO_RENDERER_H_

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

#include "frame_slot_pool.h"
#include "pipeline_types.h"

struct NativeWindow;
typedef struct NativeWindow OHNativeWindow;

namespace monitor {

class VideoRenderer {
 public:
  VideoRenderer() = default;
  ~VideoRenderer();

  VideoRenderer(const VideoRenderer&) = delete;
  VideoRenderer& operator=(const VideoRenderer&) = delete;

  // Starts the dedicated EGL/GLES3 render thread bound to `window`.
  // Takes a native window reference (caller retains ownership or releases its own).
  // 启动绑定到 `window` 的专用 EGL/GLES3 渲染线程。内部持有窗口引用。
  bool Start(OHNativeWindow* window, FrameSlotPool* pool,
             PipelineControls* controls, PipelineStats* stats);

  // Updates viewport dimensions when XComponent surface resizes.
  // 当 XComponent Surface 尺寸变化时更新视口大小。
  void OnSurfaceResized(uint32_t width, uint32_t height);

  // Wakes up the render thread immediately when a new frame is published.
  // 新帧发布时立即唤醒渲染线程以压低延迟。
  void NotifyNewFrame();

  // Stops the render thread and tears down EGL/GLES resources idempotently.
  // 幂等停止渲染线程并销毁 EGL/GLES 资源。
  void Stop();

 private:
  void RenderLoop();
  bool InitEgl();
  void DestroyEgl();
  bool InitShaders();
  void DestroyShaders();
  void EnsureFbo(uint32_t width, uint32_t height);
  void DestroyFbo();
  void RenderFrame(const FrameHandle& handle, const uint8_t* data);

  // Decodes a JPEG frame into the input texture (RGBA8). Runs on the render
  // thread only.
  // 将 JPEG 帧解码进输入纹理（RGBA8），仅在渲染线程调用。
  bool DecodeMjpegToTexture(const uint8_t* jpeg, size_t size, uint32_t width,
                            uint32_t height);

  OHNativeWindow* window_ = nullptr;
  FrameSlotPool* pool_ = nullptr;
  PipelineControls* controls_ = nullptr;
  PipelineStats* stats_ = nullptr;

  std::atomic<uint32_t> surface_width_{0};
  std::atomic<uint32_t> surface_height_{0};
  std::atomic<bool> running_{false};
  std::atomic<bool> wake_flag_{false};

  std::mutex wake_mu_;
  std::condition_variable wake_cv_;
  std::thread thread_;

  // EGL / GL state (owned exclusively by the render thread).
  // EGL / GL 状态（仅由渲染线程独占访问）。
  void* egl_display_ = nullptr;
  void* egl_context_ = nullptr;
  void* egl_surface_ = nullptr;

  uint32_t prog_yuy2_ = 0;
  uint32_t prog_hdr_ = 0;
  uint32_t prog_crt_ = 0;
  uint32_t vao_ = 0;
  uint32_t vbo_ = 0;
  uint32_t tex_input_ = 0;
  uint32_t fbo_[2]{0, 0};
  uint32_t fbo_tex_[2]{0, 0};
  uint32_t fbo_width_ = 0;
  uint32_t fbo_height_ = 0;
  uint32_t tex_width_ = 0;
  uint32_t tex_height_ = 0;

  // Ping-pong staging buffers for MJPEG RGBA uploads. The decode PixelMap is
  // released right after this function returns; a private copy keeps the GL
  // upload independent of decoder-owned shared memory.
  // MJPEG RGBA 上传用的双缓冲暂存区。解码 PixelMap 在本函数返回后即释放，
  // 私有拷贝可保证 GL 上传不再依赖解码器共享内存。
  std::vector<uint8_t> upload_buf_[2];
  uint32_t upload_buf_index_ = 0;
  uint32_t upload_buf_w_ = 0;
  uint32_t upload_buf_h_ = 0;
};

}  // namespace monitor

#endif  // FOLD_UVC_MONITOR_VIDEO_RENDERER_H_
