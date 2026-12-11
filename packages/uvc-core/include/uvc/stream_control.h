// UVC Probe/Commit control codec and stream/alt-setting selector.
// UVC Probe/Commit 控制编解码与音视频流/备用设置选择器。
//
// Platform-agnostic pure C++17: builds the exact USB control-transfer payloads
// for VS_PROBE_CONTROL / VS_COMMIT_CONTROL and UAC sampling-frequency setup,
// and selects the optimal video/audio format and isochronous/bulk alternate
// setting from a parsed UsbConfigurationDescription.
// 平台无关纯 C++17：构造 VS_PROBE_CONTROL / VS_COMMIT_CONTROL 与 UAC 采样率
// 设置的 USB 控制传输载荷，并从解析后的 UsbConfigurationDescription 中选择最优
// 音视频格式与等时/批量备用设置。

#ifndef UVC_CORE_STREAM_CONTROL_H_
#define UVC_CORE_STREAM_CONTROL_H_

#include <cstddef>
#include <cstdint>

#include "descriptor_types.h"

namespace uvc {

// ---------------------------------------------------------------------------
// UVC / UAC control transfer constants. / UVC / UAC 控制传输常量。
// ---------------------------------------------------------------------------

constexpr uint8_t kUsbReqTypeClassInterfaceOut = 0x21; // Host->Device, Class, Interface.
constexpr uint8_t kUsbReqTypeClassInterfaceIn = 0xA1;  // Device->Host, Class, Interface.
constexpr uint8_t kUsbReqTypeClassEndpointOut = 0x22;  // Host->Device, Class, Endpoint.
constexpr uint8_t kUsbReqTypeClassEndpointIn = 0xA2;   // Device->Host, Class, Endpoint.

constexpr uint8_t kUvcSetCur = 0x01;
constexpr uint8_t kUvcGetCur = 0x81;
constexpr uint8_t kUvcGetMin = 0x82;
constexpr uint8_t kUvcGetMax = 0x83;
constexpr uint8_t kUvcGetDef = 0x87;

// VideoStreaming control selectors (wValue high byte). / 视频流控制选择器（wValue 高字节）。
constexpr uint8_t kVsProbeControl = 0x01;
constexpr uint8_t kVsCommitControl = 0x02;

// UAC 1.0 endpoint control selectors. / UAC 1.0 端点控制选择器。
constexpr uint8_t kUacSamplingFreqControl = 0x01;

// Wire sizes for UVC Video Probe and Commit Controls.
// UVC 视频 Probe/Commit 控制块在传输线上的字节长度。
constexpr size_t kStreamControlSizeUvc10 = 26;
constexpr size_t kStreamControlSizeUvc11 = 34;
constexpr size_t kStreamControlSizeUvc15 = 48;

// Decoded UVC VS_PROBE_CONTROL / VS_COMMIT_CONTROL payload.
// 解码后的 UVC VS_PROBE_CONTROL / VS_COMMIT_CONTROL 载荷。
struct StreamControlBlock {
  uint16_t bmHint = 0x0001;            // Bit 0: dwFrameInterval is valid. / 位 0 表示 dwFrameInterval 有效。
  uint8_t bFormatIndex = 0;            // Selected VS format index (1-based). / 选定的格式索引（从 1 起）。
  uint8_t bFrameIndex = 0;             // Selected VS frame index (1-based). / 选定的帧索引（从 1 起）。
  uint32_t dwFrameInterval = 0;        // Desired frame interval in 100 ns units. / 目标帧间隔（100ns 单位）。
  uint16_t wKeyFrameRate = 0;          // Key frame rate (optional). / 关键帧率（可选）。
  uint16_t wPFrameRate = 0;            // P frame rate (optional). / P 帧率（可选）。
  uint16_t wCompQuality = 0;           // Compression quality (optional). / 压缩质量（可选）。
  uint16_t wCompWindowSize = 0;        // Average bit rate window (optional). / 平均码率窗口（可选）。
  uint16_t wDelay = 0;                 // Internal latency in ms (device-reported). / 设备上报内部延迟（ms）。
  uint32_t dwMaxVideoFrameSize = 0;    // Max bytes per video frame (device-reported). / 单帧最大字节数。
  uint32_t dwMaxPayloadTransferSize = 0; // Max bytes per USB payload/microframe. / 单次 USB 载荷最大字节数。

  // UVC 1.1+ fields (present when wireLength >= 34).
  // UVC 1.1+ 扩展字段（wireLength >= 34 时有效）。
  uint32_t dwClockFrequency = 0;       // Device clock frequency in Hz. / 设备时钟频率（Hz）。
  uint8_t bmFramingInfo = 0;           // Bit 0: FID required, Bit 1: EOF required. / 帧边界位支持标志。
  uint8_t bPreferedVersion = 0;        // Preferred payload format version. / 首选载荷版本。
  uint8_t bMinVersion = 0;             // Min supported version. / 最小支持版本。
  uint8_t bMaxVersion = 0;             // Max supported version. / 最大支持版本。

  // UVC 1.5 fields (present when wireLength >= 48).
  // UVC 1.5 扩展字段（wireLength >= 48 时有效）。
  uint8_t bUsage = 0;
  uint8_t bBitDepthLuma = 0;
  uint8_t bmSettings = 0;
  uint8_t bMaxNumberOfRefFramesPlus1 = 0;
  uint16_t bmRateControlModes = 0;
  uint64_t bmLayoutPerStream = 0;

  // Wire length used during encode/decode (26, 34, or 48).
  // 编解码使用的线缆字节长度（26、34 或 48）。
  size_t wireLength = kStreamControlSizeUvc10;
};

// Encodes `ctrl` into `out` using `ctrl.wireLength` (26, 34, or 48; defaults
// to 26 if unrecognized). Returns the number of bytes written, or 0 on error.
// 按 `ctrl.wireLength`（26、34 或 48；未知长度回退为 26）将 `ctrl` 编码写入
// `out`。返回写入字节数，失败返回 0。
size_t EncodeStreamControl(const StreamControlBlock& ctrl, uint8_t* out, size_t capacity);

// Decodes raw control-transfer bytes (at least 26 bytes) into `out`.
// Returns true on success, false if `data == nullptr`, `out == nullptr`, or
// `size < 26`.
// 将控制传输原始字节（至少 26 字节）解码到 `out`。成功返回 true；输入为空或不足
// 26 字节返回 false。
bool DecodeStreamControl(const uint8_t* data, size_t size, StreamControlBlock* out);

// Encodes a 3-byte little-endian UAC 1.0 sampling frequency (in Hz) for
// SET_CUR on the AudioStreaming IN endpoint.
// 将 UAC 1.0 采样率（Hz）编码为 3 字节小端载荷，用于对音频流 IN 端点下发 SET_CUR。
inline void EncodeUacSampleRate(uint32_t sample_rate_hz, uint8_t out[3]) {
  WriteLE24(out, sample_rate_hz);
}

// ---------------------------------------------------------------------------
// Stream and alternate-setting selector. / 流与备用设置选择器。
// ---------------------------------------------------------------------------

// Caller preferences when picking a video stream mode.
// 调用方选择视频流模式时的偏好配置。
struct VideoStreamPreference {
  uint16_t preferredWidth = 1920;   // Target width. / 目标宽度。
  uint16_t preferredHeight = 1080;  // Target height. / 目标高度。
  double preferredFps = 60.0;       // Target frame rate. / 目标帧率。
  double minAcceptableFps = 50.0;   // Minimum fps before falling back to MJPEG. / 触发格式回退的最低帧率阈值。
  bool preferUncompressedYuy2 = true; // Prefer YUY2 (zero decode latency) when minAcceptableFps is met. / 满足最低帧率时优先选 YUY2（零解码延迟）。
};

// Selected video streaming configuration ready for Probe/Commit.
// 已选定的视频流配置，可直接用于 Probe/Commit 协商。
struct VideoSelection {
  bool valid = false;
  uint8_t interfaceNumber = 0;      // VS bInterfaceNumber. / VS 接口编号。
  VideoFormatKind formatKind = VideoFormatKind::kMjpeg;
  bool isYuy2 = false;
  uint8_t formatIndex = 0;          // bFormatIndex. / 格式索引。
  uint8_t frameIndex = 0;           // bFrameIndex. / 帧索引。
  uint16_t width = 0;
  uint16_t height = 0;
  uint32_t frameInterval100ns = 0;  // Selected interval (100 ns). / 选定的帧间隔。
  double fps = 0.0;
  size_t expectedFrameBytes = 0;    // width*height*2 for YUY2, 0 for MJPEG. / YUY2 定长字节数，MJPEG 为 0。
  size_t maxVideoFrameSize = 0;     // Staging buffer hint from descriptor. / 帧缓冲上限提示。
  bool isIsochronous = false;
  uint8_t endpointAddress = 0;      // IN endpoint address. / IN 端点地址。

  // Builds an initial StreamControlBlock for VS_PROBE_CONTROL SET_CUR.
  // 构造用于 VS_PROBE_CONTROL SET_CUR 的初始 StreamControlBlock。
  StreamControlBlock ToProbeControl(size_t wire_length = kStreamControlSizeUvc10) const {
    StreamControlBlock ctrl;
    ctrl.bmHint = 0x0001;
    ctrl.bFormatIndex = formatIndex;
    ctrl.bFrameIndex = frameIndex;
    ctrl.dwFrameInterval = frameInterval100ns;
    ctrl.wireLength = wire_length;
    return ctrl;
  }
};

// Selected alternate setting + endpoint after Probe negotiation.
// Probe 协商后选定的备用设置与端点。
struct AltSettingSelection {
  bool valid = false;
  uint8_t altSetting = 0;
  UsbEndpointInfo endpoint;
  uint32_t bandwidthPerMicroframe = 0; // MaxPacketSize * (1 + AdditionalTransactions). / 每微帧总带宽。
};

// Selected UAC 1.0 audio streaming configuration.
// 已选定的 UAC 1.0 音频流配置。
struct AudioSelection {
  bool valid = false;
  uint8_t interfaceNumber = 0;      // AS bInterfaceNumber. / AS 接口编号。
  uint8_t altSetting = 0;           // AS bAlternateSetting carrying the ISO endpoint. / 含等时端点的备用设置。
  uint8_t endpointAddress = 0;      // ISO IN endpoint address. / 等时 IN 端点地址。
  uint16_t maxPacketSize = 0;       // Endpoint wMaxPacketSize (bits 0..10). / 端点最大包长。
  uint8_t channels = 0;             // Channel count (typically 2). / 声道数。
  uint8_t bitResolution = 0;        // Bits per sample (typically 16). / 位深。
  uint32_t sampleRateHz = 0;        // Selected sampling rate (typically 48000). / 选定采样率。
};

class StreamSelector {
 public:
  // Picks the best video format, resolution, and frame interval from `config`.
  // When `preferUncompressedYuy2` is true, YUY2 is preferred only if it can
  // reach `minAcceptableFps` at the best matching resolution; otherwise MJPEG
  // is preferred if it achieves higher FPS (critical for MS2130 on USB 2.0).
  // 从 `config` 中挑选最优视频格式、分辨率与帧间隔。当开启
  // `preferUncompressedYuy2` 时，仅当 YUY2 能在匹配分辨率达到
  // `minAcceptableFps` 才优先选择，否则优先高帧率 MJPEG（解决 MS2130 在
  // USB 2.0 下 YUY2 仅 5fps 的问题）。
  static VideoSelection SelectVideoStream(const UsbConfigurationDescription& config,
                                          const VideoStreamPreference& pref = {});

  // Picks the smallest alternate setting on `vs` whose per-microframe
  // bandwidth satisfies `maxPayloadTransferSize` (or the largest available
  // bandwidth if none reaches it). For bulk interfaces, picks the bulk
  // alternate setting directly.
  // 在 `vs` 中挑选每微帧带宽满足 `maxPayloadTransferSize` 的最小备用设置（若均
  // 不足则选最大带宽）。对于批量传输接口直接返回批量端点所在备用设置。
  static AltSettingSelection SelectAltSetting(const VideoStreamingInterface& vs,
                                              uint32_t max_payload_transfer_size);

  // Picks the best UAC 1.0 PCM AudioStreaming interface, preferring
  // `preferredSampleRateHz` (default 48000 Hz), 16-bit, stereo.
  // 挑选最优 UAC 1.0 PCM 音频流接口，优先匹配 `preferredSampleRateHz`
  // （默认 48000 Hz）、16-bit、双声道。
  static AudioSelection SelectAudioStream(const UsbConfigurationDescription& config,
                                          uint32_t preferred_sample_rate_hz = 48000);
};

}  // namespace uvc

#endif  // UVC_CORE_STREAM_CONTROL_H_
