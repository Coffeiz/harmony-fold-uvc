// Runtime probe for MJPEG/H.264 decoder hardware capability.
// MJPEG/H.264 解码器硬件能力探测。

#ifndef FOLD_UVC_MONITOR_CODEC_CAPABILITY_PROBE_H_
#define FOLD_UVC_MONITOR_CODEC_CAPABILITY_PROBE_H_

#include <cstdint>
#include <string>

namespace monitor {

struct CodecCapabilityInfo {
  bool mjpegSupported = false;
  bool mjpegHardware = false;
  std::string mjpegName;
  bool mjpeg1080p60 = false;
  int32_t mjpegMinWidth = 0;
  int32_t mjpegMaxWidth = 0;
  int32_t mjpegMinHeight = 0;
  int32_t mjpegMaxHeight = 0;
  std::string mjpegNativeBufferFormats;

  bool h264Supported = false;
  bool h264Hardware = false;
  std::string h264Name;
  bool h264HighProfile = false;
  bool h2641080p60 = false;

  int32_t videoDecoderCount = 0;
  std::string videoDecoderList;
};

// Queries OH_AVCodec_GetCapability / OH_AVCodec_GetCapabilityList. Safe to call
// on any thread; no codec instance is created.
// 查询 OH_AVCodec_GetCapability / OH_AVCodec_GetCapabilityList；不创建解码实例。
CodecCapabilityInfo ProbeCodecCapabilities();

// 1 Hz-friendly single-line rendering for hilog.
// 便于 hilog 输出的单行摘要。
std::string FormatCodecCapabilities(const CodecCapabilityInfo& info);

}  // namespace monitor

#endif  // FOLD_UVC_MONITOR_CODEC_CAPABILITY_PROBE_H_
