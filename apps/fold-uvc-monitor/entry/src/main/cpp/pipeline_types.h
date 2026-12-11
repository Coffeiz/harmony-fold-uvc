// Shared atomic configuration and runtime statistics for the native pipeline.
// 原生音视频管线共享的原子配置与运行时统计数据。

#ifndef FOLD_UVC_MONITOR_PIPELINE_TYPES_H_
#define FOLD_UVC_MONITOR_PIPELINE_TYPES_H_

#include <atomic>
#include <cstdint>

namespace monitor {

// Display aspect ratio mode controlled from ArkTS UI.
// 由 ArkTS UI 控制的画面比例模式。
enum class AspectMode : int32_t {
  kNative16x9 = 0, // Letterbox / pillarbox to 16:9. / 16:9 原比例。
  kRetro4x3 = 1,   // 4:3 retro console aspect ratio. / 4:3 复古比例。
  kFillScreen = 2, // Fill entire viewport. / 铺满屏幕。
};

// Runtime render & audio knobs updated atomically from ArkTS without locking.
// 从 ArkTS 无锁原子更新的渲染与音频参数。
struct PipelineControls {
  std::atomic<int32_t> aspectMode{static_cast<int32_t>(AspectMode::kNative16x9)};
  std::atomic<float> pseudoHdrStrength{0.0f}; // 0.0..1.0
  std::atomic<float> crtScanlineIntensity{0.0f}; // 0.0..1.0
  std::atomic<bool> bt709Matrix{true};
  std::atomic<bool> muted{false};
  std::atomic<float> volume{1.0f}; // 0.0..1.0
};

// Runtime telemetry exposed to ArkTS OSD.
// 暴露给 ArkTS OSD 面板的实时遥测统计。
struct PipelineStats {
  std::atomic<uint64_t> framesCaptured{0};
  std::atomic<uint64_t> framesDropped{0};
  std::atomic<uint64_t> framesRendered{0};
  std::atomic<uint64_t> audioBytesReceived{0};
  std::atomic<uint64_t> audioBytesOverflowed{0};
  std::atomic<uint32_t> width{0};
  std::atomic<uint32_t> height{0};
  std::atomic<bool> isYuy2{false};
  std::atomic<int64_t> lastLatencyUs{0}; // USB-frame-ready -> EGL present latency.
};

}  // namespace monitor

#endif  // FOLD_UVC_MONITOR_PIPELINE_TYPES_H_
