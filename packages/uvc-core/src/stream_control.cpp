// UVC Probe/Commit control codec and stream/alt-setting selector.
// UVC Probe/Commit 控制编解码与音视频流/备用设置选择器。

#include "uvc/stream_control.h"

#include <algorithm>
#include <cstring>

namespace uvc {
namespace {

size_t NormalizeWireLength(size_t len) {
  if (len >= kStreamControlSizeUvc15) {
    return kStreamControlSizeUvc15;
  }
  if (len >= kStreamControlSizeUvc11) {
    return kStreamControlSizeUvc11;
  }
  return kStreamControlSizeUvc10;
}

uint32_t BestIntervalForTargetFps(const VideoFrameDesc& frame, double target_fps,
                                  double* out_fps) {
  // Use floor so 60.0 fps yields 166666 (the canonical UVC 60fps interval),
  // rather than rounding up to 166667 which would skip 166666!
  // 使用向下取整，使 60.0 fps 对应标准 UVC 间隔 166666，避免四舍五入为 166667
  // 而错过 60fps 档位。
  const uint32_t target_interval =
      target_fps > 0.0 ? static_cast<uint32_t>(10000000.0 / target_fps) : 166666u;

  uint32_t chosen = frame.defaultInterval100ns;
  if (frame.intervals.continuous) {
    if (frame.intervals.min100ns > 0 && frame.intervals.max100ns >= frame.intervals.min100ns) {
      uint32_t clamped = std::max(frame.intervals.min100ns,
                                  std::min(target_interval, frame.intervals.max100ns));
      if (frame.intervals.step100ns > 0) {
        uint32_t steps = (clamped - frame.intervals.min100ns) / frame.intervals.step100ns;
        clamped = frame.intervals.min100ns + steps * frame.intervals.step100ns;
      }
      chosen = clamped;
    }
  } else if (!frame.intervals.discrete100ns.empty()) {
    // Pick the fastest discrete interval that does not exceed target fps, or
    // the fastest available if all are slower than target_fps.
    // 选择不超过目标帧率的最快离散间隔；若全部低于目标帧率则选最快可用值。
    uint32_t fastest = frame.intervals.discrete100ns.front();
    uint32_t best_at_or_below = 0;
    for (uint32_t iv : frame.intervals.discrete100ns) {
      if (iv == 0) {
        continue;
      }
      if (fastest == 0 || iv < fastest) {
        fastest = iv;
      }
      if (iv >= target_interval) {
        if (best_at_or_below == 0 || iv < best_at_or_below) {
          best_at_or_below = iv;
        }
      }
    }
    chosen = best_at_or_below != 0 ? best_at_or_below : fastest;
  }

  if (chosen == 0) {
    chosen = target_interval;
  }
  if (out_fps != nullptr) {
    *out_fps = chosen > 0 ? 10000000.0 / static_cast<double>(chosen) : 0.0;
  }
  return chosen;
}

uint32_t EffectiveBandwidth(const UsbEndpointInfo& ep) {
  return static_cast<uint32_t>(ep.MaxPacketSize()) *
         (1u + static_cast<uint32_t>(ep.AdditionalTransactions()));
}

struct CandidateScore {
  bool valid = false;
  bool meetsMinFps = false;
  bool exactResolution = false;
  uint64_t pixelDistance = 0;
  uint64_t pixelCount = 0;
  double fps = 0.0;
  bool isYuy2 = false;
  VideoSelection selection;
};

bool IsBetterCandidate(const CandidateScore& a, const CandidateScore& b, bool prefer_yuy2) {
  if (!b.valid) {
    return a.valid;
  }
  if (!a.valid) {
    return false;
  }
  // 1. Meeting minimum acceptable FPS always beats falling below it.
  // 1. 达到最低帧率阈值永远优先于未达标候选。
  if (a.meetsMinFps != b.meetsMinFps) {
    return a.meetsMinFps;
  }
  // 2. Exact resolution match beats scaled/smaller resolutions.
  // 2. 精确匹配目标分辨率优先于其他分辨率。
  if (a.exactResolution != b.exactResolution) {
    return a.exactResolution;
  }
  // 3. Closest resolution distance (tie-break: higher pixel count).
  // 3. 分辨率越接近目标越优（相同时像素总数更高者优先）。
  if (a.pixelDistance != b.pixelDistance) {
    return a.pixelDistance < b.pixelDistance;
  }
  if (a.pixelCount != b.pixelCount) {
    return a.pixelCount > b.pixelCount;
  }
  // 4. Format preference when both satisfy FPS and resolution.
  // 4. 分辨率与帧率均满足时，按偏好选择格式（YUY2 或 MJPEG）。
  if (a.isYuy2 != b.isYuy2) {
    return prefer_yuy2 ? a.isYuy2 : !a.isYuy2;
  }
  // 5. Higher FPS wins. / 5. 更高帧率胜出。
  return a.fps > b.fps;
}

}  // namespace

size_t EncodeStreamControl(const StreamControlBlock& ctrl, uint8_t* out, size_t capacity) {
  if (out == nullptr) {
    return 0;
  }
  const size_t wire_len = NormalizeWireLength(ctrl.wireLength);
  if (capacity < wire_len) {
    return 0;
  }
  std::memset(out, 0, wire_len);

  WriteLE16(out + 0, ctrl.bmHint);
  out[2] = ctrl.bFormatIndex;
  out[3] = ctrl.bFrameIndex;
  WriteLE32(out + 4, ctrl.dwFrameInterval);
  WriteLE16(out + 8, ctrl.wKeyFrameRate);
  WriteLE16(out + 10, ctrl.wPFrameRate);
  WriteLE16(out + 12, ctrl.wCompQuality);
  WriteLE16(out + 14, ctrl.wCompWindowSize);
  WriteLE16(out + 16, ctrl.wDelay);
  WriteLE32(out + 18, ctrl.dwMaxVideoFrameSize);
  WriteLE32(out + 22, ctrl.dwMaxPayloadTransferSize);

  if (wire_len >= kStreamControlSizeUvc11) {
    WriteLE32(out + 26, ctrl.dwClockFrequency);
    out[30] = ctrl.bmFramingInfo;
    out[31] = ctrl.bPreferedVersion;
    out[32] = ctrl.bMinVersion;
    out[33] = ctrl.bMaxVersion;
  }

  if (wire_len >= kStreamControlSizeUvc15) {
    out[34] = ctrl.bUsage;
    out[35] = ctrl.bBitDepthLuma;
    out[36] = ctrl.bmSettings;
    out[37] = ctrl.bMaxNumberOfRefFramesPlus1;
    WriteLE16(out + 38, ctrl.bmRateControlModes);
    WriteLE32(out + 40, static_cast<uint32_t>(ctrl.bmLayoutPerStream & 0xFFFFFFFFu));
    WriteLE32(out + 44, static_cast<uint32_t>((ctrl.bmLayoutPerStream >> 32) & 0xFFFFFFFFu));
  }

  return wire_len;
}

bool DecodeStreamControl(const uint8_t* data, size_t size, StreamControlBlock* out) {
  if (data == nullptr || out == nullptr || size < kStreamControlSizeUvc10) {
    return false;
  }
  *out = StreamControlBlock{};
  out->bmHint = ReadLE16(data + 0);
  out->bFormatIndex = data[2];
  out->bFrameIndex = data[3];
  out->dwFrameInterval = ReadLE32(data + 4);
  out->wKeyFrameRate = ReadLE16(data + 8);
  out->wPFrameRate = ReadLE16(data + 10);
  out->wCompQuality = ReadLE16(data + 12);
  out->wCompWindowSize = ReadLE16(data + 14);
  out->wDelay = ReadLE16(data + 16);
  out->dwMaxVideoFrameSize = ReadLE32(data + 18);
  out->dwMaxPayloadTransferSize = ReadLE32(data + 22);
  out->wireLength = kStreamControlSizeUvc10;

  if (size >= kStreamControlSizeUvc11) {
    out->dwClockFrequency = ReadLE32(data + 26);
    out->bmFramingInfo = data[30];
    out->bPreferedVersion = data[31];
    out->bMinVersion = data[32];
    out->bMaxVersion = data[33];
    out->wireLength = kStreamControlSizeUvc11;
  }

  if (size >= kStreamControlSizeUvc15) {
    out->bUsage = data[34];
    out->bBitDepthLuma = data[35];
    out->bmSettings = data[36];
    out->bMaxNumberOfRefFramesPlus1 = data[37];
    out->bmRateControlModes = ReadLE16(data + 38);
    const uint64_t lo = ReadLE32(data + 40);
    const uint64_t hi = ReadLE32(data + 44);
    out->bmLayoutPerStream = lo | (hi << 32);
    out->wireLength = kStreamControlSizeUvc15;
  }

  return true;
}

VideoSelection StreamSelector::SelectVideoStream(const UsbConfigurationDescription& config,
                                                 const VideoStreamPreference& pref) {
  CandidateScore best;
  for (const auto& vs : config.videoStreaming) {
    uint8_t ep_addr = vs.inputHeaderEndpointAddress;
    if (ep_addr == 0) {
      for (const auto& alt : vs.altSettings) {
        if (alt.hasEndpoint && alt.endpoint.IsDirectionIn()) {
          ep_addr = alt.endpoint.address;
          break;
        }
      }
    }
    const bool is_iso = vs.IsIsochronous();

    for (const auto& fmt : vs.formats) {
      const bool is_yuy2 = fmt.IsYuy2();
      // Only handle YUY2 or MJPEG in v1 pipeline.
      // 当前管线仅选择 YUY2 或 MJPEG 格式。
      if (fmt.kind != VideoFormatKind::kMjpeg && !is_yuy2) {
        continue;
      }

      for (const auto& frame : fmt.frames) {
        double fps = 0.0;
        const uint32_t interval = BestIntervalForTargetFps(frame, pref.preferredFps, &fps);

        CandidateScore cand;
        cand.valid = true;
        cand.meetsMinFps = (fps + 0.5) >= pref.minAcceptableFps;
        cand.exactResolution =
            (frame.width == pref.preferredWidth && frame.height == pref.preferredHeight);
        const int64_t dw = static_cast<int64_t>(frame.width) - pref.preferredWidth;
        const int64_t dh = static_cast<int64_t>(frame.height) - pref.preferredHeight;
        cand.pixelDistance = static_cast<uint64_t>(dw * dw + dh * dh);
        cand.pixelCount = static_cast<uint64_t>(frame.width) * frame.height;
        cand.fps = fps;
        cand.isYuy2 = is_yuy2;

        VideoSelection& sel = cand.selection;
        sel.valid = true;
        sel.interfaceNumber = vs.interfaceNumber;
        sel.formatKind = fmt.kind;
        sel.isYuy2 = is_yuy2;
        sel.formatIndex = fmt.formatIndex;
        sel.frameIndex = frame.frameIndex;
        sel.width = frame.width;
        sel.height = frame.height;
        sel.frameInterval100ns = interval;
        sel.fps = fps;
        sel.expectedFrameBytes =
            is_yuy2 ? static_cast<size_t>(frame.width) * frame.height * 2u : 0u;
        const size_t fallback_buf = static_cast<size_t>(frame.width) * frame.height * 2u;
        sel.maxVideoFrameSize =
            frame.maxVideoFrameBufferSize > 0 ? frame.maxVideoFrameBufferSize : fallback_buf;
        sel.isIsochronous = is_iso;
        sel.endpointAddress = ep_addr;

        if (IsBetterCandidate(cand, best, pref.preferUncompressedYuy2)) {
          best = std::move(cand);
        }
      }
    }
  }
  return best.selection;
}

AltSettingSelection StreamSelector::SelectAltSetting(const VideoStreamingInterface& vs,
                                                     uint32_t max_payload_transfer_size) {
  AltSettingSelection best_fit;
  AltSettingSelection largest;

  for (const auto& alt : vs.altSettings) {
    if (!alt.hasEndpoint || !alt.endpoint.IsDirectionIn()) {
      continue;
    }
    const uint32_t bw = EffectiveBandwidth(alt.endpoint);
    if (alt.endpoint.IsBulk()) {
      AltSettingSelection sel;
      sel.valid = true;
      sel.altSetting = alt.altSetting;
      sel.endpoint = alt.endpoint;
      sel.bandwidthPerMicroframe = bw;
      return sel;
    }

    if (!largest.valid || bw > largest.bandwidthPerMicroframe) {
      largest.valid = true;
      largest.altSetting = alt.altSetting;
      largest.endpoint = alt.endpoint;
      largest.bandwidthPerMicroframe = bw;
    }

    if (bw >= max_payload_transfer_size) {
      if (!best_fit.valid || bw < best_fit.bandwidthPerMicroframe) {
        best_fit.valid = true;
        best_fit.altSetting = alt.altSetting;
        best_fit.endpoint = alt.endpoint;
        best_fit.bandwidthPerMicroframe = bw;
      }
    }
  }

  return best_fit.valid ? best_fit : largest;
}

AudioSelection StreamSelector::SelectAudioStream(const UsbConfigurationDescription& config,
                                                 uint32_t preferred_sample_rate_hz) {
  AudioSelection best;
  int best_score = -1;

  for (const auto& as : config.audioStreaming) {
    if (!as.IsPcm() || !as.hasEndpoint || !as.endpoint.IsDirectionIn()) {
      continue;
    }

    uint32_t chosen_rate = 0;
    bool exact_rate = false;
    if (as.continuousSampleRate) {
      if (preferred_sample_rate_hz >= as.sampleRateMinHz &&
          preferred_sample_rate_hz <= as.sampleRateMaxHz) {
        chosen_rate = preferred_sample_rate_hz;
        exact_rate = true;
      } else {
        chosen_rate = as.sampleRateMaxHz;
      }
    } else if (!as.sampleRatesHz.empty()) {
      chosen_rate = as.sampleRatesHz.front();
      for (uint32_t r : as.sampleRatesHz) {
        if (r == preferred_sample_rate_hz) {
          chosen_rate = r;
          exact_rate = true;
          break;
        }
        if (r > chosen_rate) {
          chosen_rate = r;
        }
      }
    }
    if (chosen_rate == 0) {
      continue;
    }

    int score = 0;
    if (exact_rate) score += 100;
    if (as.bitResolution == 16) score += 20;
    if (as.nrChannels == 2) score += 10;

    if (score > best_score) {
      best_score = score;
      best.valid = true;
      best.interfaceNumber = as.interfaceNumber;
      best.altSetting = as.endpointAlt;
      best.endpointAddress = as.endpoint.address;
      best.maxPacketSize = as.endpoint.MaxPacketSize();
      best.channels = as.nrChannels;
      best.bitResolution = as.bitResolution;
      best.sampleRateHz = chosen_rate;
    }
  }

  return best;
}

}  // namespace uvc
