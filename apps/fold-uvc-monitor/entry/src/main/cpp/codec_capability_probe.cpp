// Implementation of the decoder hardware capability probe.
// 解码器硬件能力探测实现。

#include "codec_capability_probe.h"

#include <sstream>

#include <multimedia/player_framework/native_avcapability.h>
#include <multimedia/player_framework/native_avcodec_base.h>

namespace monitor {
namespace {

constexpr const char* kMjpegMime = "video/mjpeg";
constexpr const char* kH264Mime = "video/avc";

void FillVideoCapability(OH_AVCapability* cap, bool* supported, bool* hardware,
                         std::string* name, bool* size1080p60, OH_AVRange* width_range,
                         OH_AVRange* height_range) {
  if (cap == nullptr) {
    return;
  }
  *supported = true;
  *hardware = OH_AVCapability_IsHardware(cap);
  const char* cap_name = OH_AVCapability_GetName(cap);
  *name = cap_name != nullptr ? cap_name : "";
  *size1080p60 = OH_AVCapability_AreVideoSizeAndFrameRateSupported(cap, 1920, 1080, 60);
  OH_AVRange w{};
  OH_AVRange h{};
  if (OH_AVCapability_GetVideoWidthRange(cap, &w) == AV_ERR_OK) {
    *width_range = w;
  }
  if (OH_AVCapability_GetVideoHeightRange(cap, &h) == AV_ERR_OK) {
    *height_range = h;
  }
}

}  // namespace

CodecCapabilityInfo ProbeCodecCapabilities() {
  CodecCapabilityInfo info;

  OH_AVCapability* mjpeg = OH_AVCodec_GetCapability(kMjpegMime, false);
  OH_AVRange mjpeg_w{};
  OH_AVRange mjpeg_h{};
  FillVideoCapability(mjpeg, &info.mjpegSupported, &info.mjpegHardware, &info.mjpegName,
                      &info.mjpeg1080p60, &mjpeg_w, &mjpeg_h);
  info.mjpegMinWidth = mjpeg_w.minVal;
  info.mjpegMaxWidth = mjpeg_w.maxVal;
  info.mjpegMinHeight = mjpeg_h.minVal;
  info.mjpegMaxHeight = mjpeg_h.maxVal;
  if (mjpeg != nullptr) {
    const OH_NativeBuffer_Format* formats = nullptr;
    uint32_t format_num = 0;
    if (OH_AVCapability_GetVideoSupportedNativeBufferFormats(mjpeg, &formats, &format_num) ==
            AV_ERR_OK &&
        formats != nullptr) {
      std::ostringstream oss;
      for (uint32_t i = 0; i < format_num; ++i) {
        if (i != 0) {
          oss << ',';
        }
        oss << static_cast<int32_t>(formats[i]);
      }
      info.mjpegNativeBufferFormats = oss.str();
    }
  }

  OH_AVCapability* h264 = OH_AVCodec_GetCapability(kH264Mime, false);
  OH_AVRange h264_w{};
  OH_AVRange h264_h{};
  FillVideoCapability(h264, &info.h264Supported, &info.h264Hardware, &info.h264Name,
                      &info.h2641080p60, &h264_w, &h264_h);
  if (h264 != nullptr) {
    const int32_t* profiles = nullptr;
    uint32_t profile_num = 0;
    if (OH_AVCapability_GetSupportedProfiles(h264, &profiles, &profile_num) == AV_ERR_OK &&
        profiles != nullptr) {
      for (uint32_t i = 0; i < profile_num; ++i) {
        if (profiles[i] == static_cast<int32_t>(AVC_PROFILE_HIGH)) {
          info.h264HighProfile = true;
          break;
        }
      }
    }
  }

  uint32_t decoder_count = 0;
  OH_AVCapability** decoders =
      OH_AVCodec_GetCapabilityList(OH_AVCODEC_TYPE_VIDEO_DECODER, &decoder_count);
  if (decoders != nullptr) {
    info.videoDecoderCount = static_cast<int32_t>(decoder_count);
    std::ostringstream oss;
    for (uint32_t i = 0; i < decoder_count; ++i) {
      if (i != 0) {
        oss << ';';
      }
      const char* cap_name = OH_AVCapability_GetName(decoders[i]);
      oss << (cap_name != nullptr ? cap_name : "?");
      oss << (OH_AVCapability_IsHardware(decoders[i]) ? "/hw" : "/sw");
      const char* mime = OH_AVCapability_GetMimeType(decoders[i]);
      if (mime != nullptr) {
        oss << '/' << mime;
      }
    }
    info.videoDecoderList = oss.str();
  }

  return info;
}

std::string FormatCodecCapabilities(const CodecCapabilityInfo& info) {
  std::ostringstream oss;
  oss << "mjpeg supported=" << (info.mjpegSupported ? 1 : 0)
      << " hw=" << (info.mjpegHardware ? 1 : 0) << " name=" << info.mjpegName
      << " 1080p60=" << (info.mjpeg1080p60 ? 1 : 0) << " w=" << info.mjpegMinWidth << '-'
      << info.mjpegMaxWidth << " h=" << info.mjpegMinHeight << '-' << info.mjpegMaxHeight
      << " nbFormats=" << info.mjpegNativeBufferFormats << " | h264 supported="
      << (info.h264Supported ? 1 : 0) << " hw=" << (info.h264Hardware ? 1 : 0)
      << " name=" << info.h264Name << " high=" << (info.h264HighProfile ? 1 : 0)
      << " 1080p60=" << (info.h2641080p60 ? 1 : 0) << " | videoDecoders="
      << info.videoDecoderCount << " [" << info.videoDecoderList << "]";
  return oss.str();
}

}  // namespace monitor
