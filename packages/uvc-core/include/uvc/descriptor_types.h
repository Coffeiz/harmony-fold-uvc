// uvc-core descriptor types: plain data model shared by the parser and callers.
// uvc-core 描述符类型：解析器与调用方共享的纯数据模型。
//
// This library is intentionally platform-agnostic pure C++17: no HarmonyOS NDK,
// no libusb, no OS-specific headers are allowed here.
// 本库刻意保持平台无关的纯 C++17：严禁引入鸿蒙 NDK、libusb 或系统特定头文件。
//
// Field byte layouts follow the USB 2.0 specification, the USB Video Class 1.x
// specification and the USB Audio Class 1.0 specification. All multi-byte
// fields in raw descriptors are little-endian.
// 字段字节布局遵循 USB 2.0 规范、USB Video Class 1.x 规范与 USB Audio Class 1.0
// 规范。原始描述符中的多字节字段均为小端序。

#ifndef UVC_CORE_DESCRIPTOR_TYPES_H_
#define UVC_CORE_DESCRIPTOR_TYPES_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace uvc {

// ---------------------------------------------------------------------------
// Raw descriptor constants. / 原始描述符常量。
// ---------------------------------------------------------------------------

// bDescriptorType values. / bDescriptorType 取值。
constexpr uint8_t kDescConfiguration = 0x02;
constexpr uint8_t kDescInterface = 0x04;
constexpr uint8_t kDescEndpoint = 0x05;
constexpr uint8_t kDescInterfaceAssociation = 0x0B;
constexpr uint8_t kDescCsInterface = 0x24;  // Class-Specific Interface. / 类特定接口。
constexpr uint8_t kDescCsEndpoint = 0x25;   // Class-Specific Endpoint. / 类特定端点。

// bInterfaceClass values. / bInterfaceClass 取值。
constexpr uint8_t kClassAudio = 0x01;
constexpr uint8_t kClassVideo = 0x0E;

// bInterfaceSubClass values. / bInterfaceSubClass 取值。
constexpr uint8_t kSubclassAudioControl = 0x01;
constexpr uint8_t kSubclassAudioStreaming = 0x02;
constexpr uint8_t kSubclassVideoControl = 0x01;
constexpr uint8_t kSubclassVideoStreaming = 0x02;

// UVC VideoControl/VideoStreaming CS_INTERFACE subtypes.
// UVC VideoControl/VideoStreaming 类特定接口子类型。
constexpr uint8_t kVcHeader = 0x01;
constexpr uint8_t kVcInputTerminal = 0x02;
constexpr uint8_t kVcOutputTerminal = 0x03;
constexpr uint8_t kVcProcessingUnit = 0x05;
constexpr uint8_t kVsInputHeader = 0x01;
constexpr uint8_t kVsStillImageFrame = 0x03;
constexpr uint8_t kVsFormatUncompressed = 0x04;
constexpr uint8_t kVsFrameUncompressed = 0x05;
constexpr uint8_t kVsFormatMjpeg = 0x06;
constexpr uint8_t kVsFrameMjpeg = 0x07;

// UAC 1.0 CS_INTERFACE subtypes and format tags.
// UAC 1.0 类特定接口子类型与格式标签。
constexpr uint8_t kAcHeader = 0x01;
constexpr uint8_t kAsGeneral = 0x01;
constexpr uint8_t kAsFormatType = 0x02;
constexpr uint8_t kAsFormatTypeI = 0x01;     // Type I PCM. / Type I PCM。
constexpr uint16_t kAsFormatTagPcm = 0x0001; // wFormatTag for PCM. / PCM 的 wFormatTag。

// YUY2 (YUYV) 16-bit uncompressed video format GUID:
// 32595559-0000-0010-8000-00AA00389B71. The first four bytes spell "YUY2" in
// ASCII, which is how UVC tags its uncompressed GUIDs.
// YUY2（YUYV）16 位未压缩视频格式 GUID。前四个字节为 ASCII 的 "YUY2"，这是 UVC
// 未压缩格式 GUID 的标记方式。
inline constexpr std::array<uint8_t, 16> kGuidYuy2 = {
    {'Y', 'U', 'Y', '2', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

// ---------------------------------------------------------------------------
// Little-endian read helpers. / 小端读取辅助函数。
// ---------------------------------------------------------------------------

inline uint32_t ReadLE24(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16);
}

inline uint16_t ReadLE16(const uint8_t* p) {
  return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                               (static_cast<uint16_t>(p[1]) << 8));
}

inline uint32_t ReadLE32(const uint8_t* p) {
  return ReadLE24(p) | (static_cast<uint32_t>(p[3]) << 24);
}

// Little-endian write helpers. / 小端写入辅助函数。
inline void WriteLE16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
}

inline void WriteLE24(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
}

inline void WriteLE32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

// Formats a 16-byte GUID into canonical lowercase string form, e.g.
// "32595559-0000-0010-8000-00aa00389b71". Useful for diagnostics and logging.
// 将 16 字节 GUID 格式化为规范的小写字符串，例如
// "32595559-0000-0010-8000-00aa00389b71"。用于诊断与日志。
std::string GuidToString(const std::array<uint8_t, 16>& guid);

// Returns true when the GUID equals the standard YUY2 format GUID.
// 当 GUID 等于标准 YUY2 格式 GUID 时返回 true。
inline bool IsYuy2Guid(const std::array<uint8_t, 16>& guid) {
  return guid == kGuidYuy2;
}

// ---------------------------------------------------------------------------
// Parsed data model. / 解析后的数据模型。
// ---------------------------------------------------------------------------

// One USB endpoint descriptor (standard). / 标准 USB 端点描述符。
struct UsbEndpointInfo {
  uint8_t address = 0;           // bEndpointAddress. Bit 7 = IN direction. / 位 7 表示 IN 方向。
  uint8_t attributes = 0;        // bmAttributes: transfer/sync/usage. / 传输/同步/用途类型。
  uint16_t rawMaxPacketSize = 0; // Raw wMaxPacketSize. / 原始 wMaxPacketSize。
  uint8_t interval = 0;          // bInterval. / 轮询间隔。

  // True when this endpoint is an IN endpoint (device to host).
  // 当该端点为 IN 端点（设备到主机方向）时返回 true。
  bool IsDirectionIn() const { return (address & 0x80) != 0; }

  // Isochronous transfer (bits 0..1 of bmAttributes == 01b).
  // 等时传输（bmAttributes 位 0..1 == 01b）。
  bool IsIsochronous() const { return (attributes & 0x03) == 0x01; }

  // Bulk transfer (bits 0..1 of bmAttributes == 10b).
  // 批量传输（bmAttributes 位 0..1 == 10b）。
  bool IsBulk() const { return (attributes & 0x03) == 0x02; }

  // Effective per-microframe/transaction packet size (bits 0..10).
  // 每微帧/事务的有效包大小（位 0..10）。
  uint16_t MaxPacketSize() const {
    return static_cast<uint16_t>(rawMaxPacketSize & 0x07FF);
  }

  // Additional transactions per (micro)frame (bits 11..12); multiply by
  // MaxPacketSize() to get the total bandwidth per (micro)frame.
  // 每微帧的附加事务数（位 11..12）；乘以 MaxPacketSize() 得到每微帧总带宽。
  uint8_t AdditionalTransactions() const {
    return static_cast<uint8_t>((rawMaxPacketSize >> 11) & 0x03);
  }
};

// Supported video frame formats. / 支持的视频帧格式。
enum class VideoFormatKind {
  kUncompressed, // VS_FORMAT_UNCOMPRESSED (e.g. YUY2). / 未压缩格式（如 YUY2）。
  kMjpeg,        // VS_FORMAT_MJPEG. / MJPEG 格式。
};

// Frame interval list of one frame descriptor. Intervals are in 100 ns units
// (60 fps = 166666, 30 fps = 333333) per the UVC specification.
// 单个帧描述符的帧间隔列表。按 UVC 规范，间隔单位为 100ns
// （60fps = 166666，30fps = 333333）。
struct FrameIntervalInfo {
  bool continuous = false;          // bFrameIntervalType == 0. / 连续帧率。
  uint32_t min100ns = 0;            // Continuous minimum. / 连续模式最小值。
  uint32_t max100ns = 0;            // Continuous maximum. / 连续模式最大值。
  uint32_t step100ns = 0;           // Continuous step. / 连续模式步进。
  std::vector<uint32_t> discrete100ns; // Discrete interval list. / 离散间隔列表。
};

// One VS_FRAME_* descriptor: a resolution plus its supported frame rates.
// 单个 VS_FRAME_* 描述符：一种分辨率及其支持的帧率。
struct VideoFrameDesc {
  uint8_t frameIndex = 0;             // bFrameIndex (1-based ordinal). / 帧索引（从 1 起）。
  uint16_t width = 0;                 // wWidth. / 宽度。
  uint16_t height = 0;                // wHeight. / 高度。
  uint32_t maxVideoFrameBufferSize = 0; // dwMaxVideoFrameBufferSize. / 最大帧缓冲字节数。
  uint32_t defaultInterval100ns = 0;  // dwDefaultFrameInterval. / 默认帧间隔。
  FrameIntervalInfo intervals;        // Interval list. / 帧间隔列表。

  // Frame rate in fps for the first/default discrete interval, 0 when unknown
  // or continuous. Convenience helper for logging and UI.
  // 首个（默认）离散间隔对应的帧率（fps）；未知或连续模式时为 0。便于日志与 UI 使用。
  double DefaultFps() const {
    if (intervals.continuous || intervals.discrete100ns.empty()) {
      return 0.0;
    }
    const uint32_t interval = intervals.discrete100ns.front();
    return interval == 0 ? 0.0 : 10000000.0 / static_cast<double>(interval);
  }
};

// One VS_FORMAT_* descriptor. / 单个 VS_FORMAT_* 描述符。
struct VideoFormatDesc {
  VideoFormatKind kind = VideoFormatKind::kMjpeg; // Format kind. / 格式类别。
  uint8_t formatIndex = 0;    // bFormatIndex (1-based ordinal within the VS interface). / 格式索引（接口内从 1 起）。
  std::array<uint8_t, 16> guid = {}; // Uncompressed GUID (e.g. YUY2). / 未压缩格式 GUID（如 YUY2）。
  std::vector<VideoFrameDesc> frames; // Frame descriptors of this format. / 该格式的帧描述符列表。

  // True when this uncompressed format carries the standard YUY2 GUID.
  // 当未压缩格式携带标准 YUY2 GUID 时返回 true。
  bool IsYuy2() const { return kind == VideoFormatKind::kUncompressed && IsYuy2Guid(guid); }
};

// One alternate setting of a VideoStreaming interface and its optional
// endpoint. Bandwidth grows with the alternate setting number on isochronous
// devices; bulk devices usually expose a single bulk endpoint at alt 0/1.
// VideoStreaming 接口的一个备用设置（Alternate Setting）及其可选端点。等时设备的
// 带宽随备用设置编号增大；批量设备通常在 alt 0/1 暴露单个批量端点。
struct VsAltSetting {
  uint8_t altSetting = 0;  // bAlternateSetting. / 备用设置编号。
  bool hasEndpoint = false; // Whether an endpoint descriptor was seen. / 是否包含端点描述符。
  UsbEndpointInfo endpoint; // Endpoint of this alt setting. / 该备用设置的端点。
};

// One UVC VideoStreaming interface. / 单个 UVC VideoStreaming 接口。
struct VideoStreamingInterface {
  uint8_t interfaceNumber = 0;        // bInterfaceNumber. / 接口编号。
  bool hasInputHeader = false;        // VS_INPUT_HEADER parsed. / 是否解析到 VS_INPUT_HEADER。
  uint8_t inputHeaderEndpointAddress = 0; // bEndpointAddress of VS_INPUT_HEADER. / VS 输入头中的端点地址。
  uint8_t terminalLink = 0;           // bTerminalLink of VS_INPUT_HEADER. / VS 输入头中的终端链接。
  std::vector<VsAltSetting> altSettings; // Alternate settings with endpoints. / 各备用设置及其端点。
  std::vector<VideoFormatDesc> formats;  // Formats announced by this interface. / 该接口声明的格式列表。

  // Finds an alternate setting by number; returns nullptr when absent.
  // 按编号查找备用设置；不存在时返回 nullptr。
  const VsAltSetting* FindAlt(uint8_t alt) const {
    for (const auto& a : altSettings) {
      if (a.altSetting == alt) {
        return &a;
      }
    }
    return nullptr;
  }

  // True when any alternate setting carries an isochronous endpoint.
  // 任一备用设置携带等时端点时返回 true。
  bool IsIsochronous() const {
    for (const auto& a : altSettings) {
      if (a.hasEndpoint && a.endpoint.IsIsochronous()) {
        return true;
      }
    }
    return false;
  }

  // True when any alternate setting carries a bulk endpoint.
  // 任一备用设置携带批量端点时返回 true。
  bool IsBulk() const {
    for (const auto& a : altSettings) {
      if (a.hasEndpoint && a.endpoint.IsBulk()) {
        return true;
      }
    }
    return false;
  }

  // Finds the first format of the given kind; nullptr when absent.
  // 查找首个指定类别的格式；不存在时返回 nullptr。
  const VideoFormatDesc* FindFormat(VideoFormatKind kind) const {
    for (const auto& f : formats) {
      if (f.kind == kind) {
        return &f;
      }
    }
    return nullptr;
  }
};

// One UAC 1.0 AudioStreaming interface (Type I PCM, e.g. 48 kHz / 16-bit /
// 2-channel). / 单个 UAC 1.0 AudioStreaming 接口（Type I PCM，如 48kHz / 16 位 /
// 双声道）。
struct AudioStreamingInterface {
  uint8_t interfaceNumber = 0;  // bInterfaceNumber. / 接口编号。
  bool hasGeneral = false;      // AS_GENERAL parsed. / 是否解析到 AS_GENERAL。
  uint8_t terminalLink = 0;     // AS_GENERAL bTerminalLink. / AS_GENERAL 终端链接。
  uint16_t formatTag = 0;       // AS_GENERAL wFormatTag (0x0001 = PCM). / 格式标签（0x0001 为 PCM）。
  uint8_t nrChannels = 0;       // bNrChannels. / 声道数。
  uint8_t subframeSize = 0;     // bSubframeSize (bytes per sample). / 每样本字节数。
  uint8_t bitResolution = 0;    // bBitResolution. / 位深。
  bool continuousSampleRate = false; // bSamFreqType == 0. / 连续采样率。
  uint32_t sampleRateMinHz = 0; // Continuous minimum. / 连续模式最小采样率。
  uint32_t sampleRateMaxHz = 0; // Continuous maximum. / 连续模式最大采样率。
  std::vector<uint32_t> sampleRatesHz; // Discrete sample rates. / 离散采样率列表。
  bool hasEndpoint = false;     // Iso data endpoint present. / 是否含等时数据端点。
  uint8_t endpointAlt = 0;      // Alt setting owning the endpoint. / 端点所属备用设置。
  UsbEndpointInfo endpoint;     // Iso IN endpoint. / 等时 IN 端点。

  // True for PCM (wFormatTag 0x0001). / wFormatTag 为 0x0001 时返回 true。
  bool IsPcm() const { return formatTag == kAsFormatTagPcm; }
};

// Full parse result of one USB configuration. / 单个 USB 配置的完整解析结果。
struct UsbConfigurationDescription {
  bool hasDeviceDescriptor = false; // Optional 18-byte device descriptor was provided. / 是否提供了可选的 18 字节设备描述符。
  uint16_t idVendor = 0;            // idVendor (from device descriptor). / 厂商 ID。
  uint16_t idProduct = 0;           // idProduct (from device descriptor). / 产品 ID。
  uint16_t configTotalLength = 0;   // wTotalLength of the configuration. / 配置描述符总长。
  bool hasVideoControl = false;     // VideoControl interface present. / 含 VideoControl 接口。
  uint8_t videoControlInterface = 0; // VideoControl bInterfaceNumber. / VideoControl 接口编号。
  uint32_t videoControlClockHz = 0; // VC header dwClockFrequency. / VC 头部时钟频率。
  bool hasAudioControl = false;     // AudioControl interface present. / 含 AudioControl 接口。
  std::vector<VideoStreamingInterface> videoStreaming; // VS interfaces. / VideoStreaming 接口列表。
  std::vector<AudioStreamingInterface> audioStreaming; // AS interfaces. / AudioStreaming 接口列表。
};

}  // namespace uvc

#endif  // UVC_CORE_DESCRIPTOR_TYPES_H_
