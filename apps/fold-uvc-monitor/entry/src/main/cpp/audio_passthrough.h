// Low-latency UAC PCM audio passthrough using HarmonyOS OHAudio.
// 基于鸿蒙 OHAudio 的低延迟 UAC PCM 音频直通模块。

#ifndef FOLD_UVC_MONITOR_AUDIO_PASSTHROUGH_H_
#define FOLD_UVC_MONITOR_AUDIO_PASSTHROUGH_H_

#include <atomic>
#include <cstdint>

#include "pipeline_types.h"
#include "uvc/ring_buffer.h"

struct OH_AudioRendererStruct;
typedef struct OH_AudioRendererStruct OH_AudioRenderer;

namespace monitor {

class AudioPassthrough {
 public:
  // 64 KB lock-free PCM ring (~340 ms max buffer @ 48 kHz 16-bit stereo).
  // 64 KB 无锁 PCM 环形缓冲（48 kHz 16 位双声道下最大约 340 ms，超限自动丢弃防堆积）。
  static constexpr size_t kRingCapacity = 65536;

  AudioPassthrough() = default;
  ~AudioPassthrough();

  AudioPassthrough(const AudioPassthrough&) = delete;
  AudioPassthrough& operator=(const AudioPassthrough&) = delete;

  // Starts OHAudio renderer in FAST latency mode. Control thread only.
  // 以 FAST 低延迟模式启动 OHAudio 播放器。仅限控制线程。
  bool Start(uint32_t sample_rate_hz, uint8_t channels, uint8_t bit_resolution,
             PipelineControls* controls, PipelineStats* stats);

  // Stops and releases OHAudio resources idempotently. Control thread only.
  // 幂等停止并释放 OHAudio 资源。仅限控制线程。
  void Stop();

  // USB thread hot path: pushes raw PCM bytes without blocking or locking.
  // USB 线程热路径：无阻塞无锁写入原始 PCM 数据。
  void PushPcm(const uint8_t* data, size_t size);

 private:
  static int32_t OnWriteData(OH_AudioRenderer* renderer, void* user_data,
                             void* buffer, int32_t length);

  uvc::SpscByteRing<kRingCapacity> ring_;
  PipelineControls* controls_ = nullptr;
  PipelineStats* stats_ = nullptr;
  OH_AudioRenderer* renderer_ = nullptr;
  uint8_t channels_ = 2;
  uint8_t bit_resolution_ = 16;
  std::atomic<bool> running_{false};
};

}  // namespace monitor

#endif  // FOLD_UVC_MONITOR_AUDIO_PASSTHROUGH_H_
