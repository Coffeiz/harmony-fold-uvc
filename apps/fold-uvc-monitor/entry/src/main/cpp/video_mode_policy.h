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
//     hardware video decoders are AVC/HEVC/VVC. MJPEG has no hardware decoder,
//     so Surface-mode decoding is impossible.
//   * With the default AUTO PixelMap allocator, OH_ImageSourceNative picked a
//     DMA/hardware JPEG path that fails on this SoC (JPEGDEC ioctl error) and
//     fell back after ~410-420 ms/frame (~3 fps).
//   * Forcing IMAGE_ALLOCATOR_TYPE_SHARE_MEMORY keeps decoding on the CPU path:
//     1920x1080@60 MJPEG decodes in ~10-17 ms/frame and sustains ~54-60 fps at
//     ~15 ms latency, verified over a 90 s run.
//   * 1280x720@60 MJPEG also works (~45-60 fps) and is used as fallback if a
//     future build cannot sustain 1080p.
//   * 1280x720 YUY2 is uncompressed (1.84 MB/frame); with 6 concurrent 16 KiB
//     bulk requests the link tops out around 21 MB/s (~12 fps), so YUY2 is not
//     viable on this USB 2.0-class link and stays behind a switch.
// 真机实测（SPN-W52、API 26、UGREEN 25773）：
//   * OH_AVCodec_GetCapability("video/mjpeg", false) 返回
//     OH.Media.Codec.Decoder.Video.MJPEG 且 IsHardware()==false；硬件解码器
//     仅有 AVC/HEVC/VVC，MJPEG 无硬解，无法走 Surface 模式。
//   * 默认 AUTO PixelMap 分配器下，OH_ImageSourceNative 选择了本 SoC 上会失败
//     的 DMA/硬件 JPEG 通路（JPEGDEC ioctl 报错），回退后约 410-420 ms/帧
//     （约 3 fps）。
//   * 强制 IMAGE_ALLOCATOR_TYPE_SHARE_MEMORY 后保持在 CPU 解码路径：
//     1920x1080@60 MJPEG 约 10-17 ms/帧，90 秒长跑稳定在约 54-60 fps、
//     延迟约 15 ms。
//   * 1280x720@60 MJPEG 同样可用（约 45-60 fps），作为无法维持 1080p 时的回退。
//   * 1280x720 YUY2 为未压缩 1.84 MB/帧；6 路并发 16 KiB 批量传输下链路
//     上限约 21 MB/s（约 12 fps），不具备可行性，故保留在开关后。
inline uvc::VideoStreamPreference PreferredVideoMode() {
  uvc::VideoStreamPreference pref;
  pref.preferredWidth = 1920;
  pref.preferredHeight = 1080;
  pref.preferredFps = 60.0;
  pref.minAcceptableFps = 50.0;
  pref.preferUncompressedYuy2 = false;
  return pref;
}

// Opt-in YUY2 preference for USB 3.x links (uncompressed, zero decode cost).
// 面向 USB 3.x 链路的 YUY2 偏好（未压缩、零解码开销），默认不启用。
inline uvc::VideoStreamPreference PreferredYuy2Mode() {
  uvc::VideoStreamPreference pref = PreferredVideoMode();
  pref.preferredWidth = 1920;
  pref.preferredHeight = 1080;
  pref.preferredFps = 60.0;
  pref.minAcceptableFps = 50.0;
  pref.preferUncompressedYuy2 = true;
  return pref;
}

}  // namespace monitor

#endif  // FOLD_UVC_MONITOR_VIDEO_MODE_POLICY_H_
