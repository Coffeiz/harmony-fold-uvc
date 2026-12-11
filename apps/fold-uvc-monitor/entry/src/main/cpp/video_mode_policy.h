// Shared UVC video mode preference applied by both the ArkTS bridge
// (prepareSession) and the native transfer loop, so Probe/Commit and frame
// assembly always agree on format, resolution and frame rate.
// ArkTS 桥接层（prepareSession）与原生传输循环共用的 UVC 视频模式偏好，
// 确保 Probe/Commit 与拼帧始终使用一致的格式、分辨率与帧率。

#ifndef FOLD_UVC_MONITOR_VIDEO_MODE_POLICY_H_
#define FOLD_UVC_MONITOR_VIDEO_MODE_POLICY_H_

#include "uvc/stream_control.h"

namespace monitor {

// On-device measurements (SPN-W52, API 26, UGREEN 25773):
//   * OH_AVCodec_GetCapability("video/mjpeg", false) resolves to
//     OH.Media.Codec.Decoder.Video.MJPEG with IsHardware() == false; the only
//     hardware video decoders are AVC/HEVC/VVC. MJPEG hardware decode does not
//     exist, so a Surface-mode decoder cannot be used.
//   * 1920x1080@60 MJPEG software decode costs ~410-420 ms/frame -> ~3 fps.
//   * 1280x720@60 MJPEG software decode costs ~8-13 ms/frame; combined with
//     EGL present this reaches ~57-60 fps at ~12 ms latency.
//   * 1280x720 YUY2 is uncompressed (1.84 MB/frame). With 6 concurrent 16 KiB
//     bulk requests the link tops out around 21 MB/s (~12 fps), so YUY2 cannot
//     reach 30 fps on this USB 2.0-class link.
// Therefore prefer MJPEG at 720p60: it is the only mode that meets the
// 30 fps / 20 ms target. YUY2 support stays implemented behind this switch.
// 真机实测（SPN-W52、API 26、UGREEN 25773）：
//   * OH_AVCodec_GetCapability("video/mjpeg", false) 返回
//     OH.Media.Codec.Decoder.Video.MJPEG 且 IsHardware()==false；硬件解码器
//     仅有 AVC/HEVC/VVC，不存在 MJPEG 硬解，故无法走 Surface 模式。
//   * 1920x1080@60 MJPEG 软解约 410-420 ms/帧（约 3 fps）。
//   * 1280x720@60 MJPEG 软解约 8-13 ms/帧，叠加 EGL 呈现可达约 57-60 fps、
//     延迟约 12 ms。
//   * 1280x720 YUY2 为未压缩 1.84 MB/帧；6 路并发 16 KiB 批量传输下链路
//     上限约 21 MB/s（约 12 fps），无法达到 30 fps。
// 因此优先 720p60 MJPEG —— 唯一满足 30fps/20ms 目标的模式；YUY2 实现保留，
// 仅通过此开关切换。
inline uvc::VideoStreamPreference PreferredVideoMode() {
  uvc::VideoStreamPreference pref;
  pref.preferredWidth = 1280;
  pref.preferredHeight = 720;
  pref.preferredFps = 60.0;
  pref.minAcceptableFps = 50.0;
  pref.preferUncompressedYuy2 = false;
  return pref;
}

// Opt-in YUY2 preference for USB 3.x links (uncompressed, zero decode cost).
// 面向 USB 3.x 链路的 YUY2 偏好（未压缩、零解码开销），默认不启用。
inline uvc::VideoStreamPreference PreferredYuy2Mode() {
  uvc::VideoStreamPreference pref = PreferredVideoMode();
  pref.preferredFps = 30.0;
  pref.minAcceptableFps = 25.0;
  pref.preferUncompressedYuy2 = true;
  return pref;
}

}  // namespace monitor

#endif  // FOLD_UVC_MONITOR_VIDEO_MODE_POLICY_H_
