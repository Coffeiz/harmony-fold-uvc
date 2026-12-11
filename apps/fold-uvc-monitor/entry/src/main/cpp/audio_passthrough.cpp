// Low-latency UAC PCM audio passthrough implementation using OHAudio.
// 基于 OHAudio 的低延迟 UAC PCM 音频直通实现。

#include "audio_passthrough.h"

#include <algorithm>
#include <cstring>

#include <hilog/log.h>
#include <ohaudio/native_audiorenderer.h>
#include <ohaudio/native_audiostreambuilder.h>

namespace monitor {
namespace {

constexpr unsigned int kLogDomain = 0xFF00;
constexpr const char* kLogTag = "FoldUvcAudio";

}  // namespace

AudioPassthrough::~AudioPassthrough() {
  Stop();
}

bool AudioPassthrough::Start(uint32_t sample_rate_hz, uint8_t channels,
                             uint8_t bit_resolution, PipelineControls* controls,
                             PipelineStats* stats) {
  Stop();
  if (sample_rate_hz == 0 || channels == 0) {
    return false;
  }

  controls_ = controls;
  stats_ = stats;
  channels_ = channels;
  bit_resolution_ = bit_resolution;
  ring_.Reset();

  OH_AudioStreamBuilder* builder = nullptr;
  if (OH_AudioStreamBuilder_Create(&builder, AUDIOSTREAM_TYPE_RENDERER) != AUDIOSTREAM_SUCCESS ||
      builder == nullptr) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "OH_AudioStreamBuilder_Create failed");
    return false;
  }

  OH_AudioStreamBuilder_SetSamplingRate(builder, static_cast<int32_t>(sample_rate_hz));
  OH_AudioStreamBuilder_SetChannelCount(builder, static_cast<int32_t>(channels));
  OH_AudioStreamBuilder_SetSampleFormat(builder, AUDIOSTREAM_SAMPLE_S16LE);
  OH_AudioStreamBuilder_SetEncodingType(builder, AUDIOSTREAM_ENCODING_TYPE_RAW);
  OH_AudioStreamBuilder_SetLatencyMode(builder, AUDIOSTREAM_LATENCY_MODE_FAST);
  OH_AudioStreamBuilder_SetRendererInfo(builder, AUDIOSTREAM_USAGE_GAME);

  OH_AudioRenderer_Callbacks callbacks{};
  callbacks.OH_AudioRenderer_OnWriteData = &AudioPassthrough::OnWriteData;
  OH_AudioStreamBuilder_SetRendererCallback(builder, callbacks, this);

  OH_AudioRenderer* renderer = nullptr;
  const OH_AudioStream_Result gen_res =
      OH_AudioStreamBuilder_GenerateRenderer(builder, &renderer);
  OH_AudioStreamBuilder_Destroy(builder);

  if (gen_res != AUDIOSTREAM_SUCCESS || renderer == nullptr) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                 "OH_AudioStreamBuilder_GenerateRenderer failed: %d", gen_res);
    return false;
  }

  renderer_ = renderer;
  running_.store(true, std::memory_order_release);

  const OH_AudioStream_Result start_res = OH_AudioRenderer_Start(renderer_);
  if (start_res != AUDIOSTREAM_SUCCESS) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                 "OH_AudioRenderer_Start failed: %d", start_res);
    Stop();
    return false;
  }

  OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
               "AudioPassthrough started: %u Hz, %u ch, %u bit",
               sample_rate_hz, channels, bit_resolution);
  return true;
}

void AudioPassthrough::Stop() {
  running_.store(false, std::memory_order_release);
  if (renderer_ != nullptr) {
    OH_AudioRenderer_Stop(renderer_);
    OH_AudioRenderer_Release(renderer_);
    renderer_ = nullptr;
  }
  ring_.Reset();
}

void AudioPassthrough::PushPcm(const uint8_t* data, size_t size) {
  if (!running_.load(std::memory_order_acquire) || data == nullptr || size == 0) {
    return;
  }
  const size_t written = ring_.Write(data, size);
  if (stats_ != nullptr) {
    stats_->audioBytesReceived.fetch_add(written, std::memory_order_relaxed);
    stats_->audioBytesOverflowed.store(ring_.OverflowedBytes(), std::memory_order_relaxed);
  }
}

int32_t AudioPassthrough::OnWriteData(OH_AudioRenderer* /*renderer*/, void* user_data,
                                      void* buffer, int32_t length) {
  auto* self = static_cast<AudioPassthrough*>(user_data);
  if (self == nullptr || buffer == nullptr || length <= 0) {
    return 0;
  }

  auto* out = static_cast<uint8_t*>(buffer);
  const size_t req = static_cast<size_t>(length);

  if (!self->running_.load(std::memory_order_acquire)) {
    std::memset(out, 0, req);
    return 0;
  }

  const size_t read = self->ring_.Read(out, req);
  if (read < req) {
    // Underrun: pad remainder with silence to avoid stale audio repeats.
    // 欠载时用静音填充剩余采样，避免杂音或阻塞。
    std::memset(out + read, 0, req - read);
  }

  if (self->controls_ != nullptr) {
    const bool muted = self->controls_->muted.load(std::memory_order_relaxed);
    const float vol = std::max(0.0f, std::min(1.0f,
                        self->controls_->volume.load(std::memory_order_relaxed)));
    if (muted || vol <= 0.001f) {
      std::memset(out, 0, req);
    } else if (vol < 0.999f && self->bit_resolution_ == 16) {
      auto* samples = reinterpret_cast<int16_t*>(out);
      const size_t sample_count = read / sizeof(int16_t);
      for (size_t i = 0; i < sample_count; ++i) {
        samples[i] = static_cast<int16_t>(static_cast<float>(samples[i]) * vol);
      }
    }
  }
  return 0;
}

}  // namespace monitor
