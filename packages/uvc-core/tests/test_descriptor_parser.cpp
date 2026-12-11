// DescriptorParser unit tests: a synthetic MS2130-style UVC + UAC 1.0
// configuration descriptor is assembled byte-by-byte (little-endian, per the
// USB/UVC/UAC specifications) and the parsed model is verified.
// DescriptorParser 单元测试：按 USB/UVC/UAC 规范逐字节（小端）构造合成的
// MS2130 风格 UVC + UAC 1.0 配置描述符，并校验解析结果模型。
//
// NOTE: VID/PID-style constants below exist only in this test fixture; the
// production library never matches vendor or product IDs (project red line).
// 注意：下述 VID/PID 类常量仅用于测试夹具；产品库绝不匹配厂商/产品 ID（项目红线）。

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "test_util.h"
#include "uvc/descriptor_parser.h"
#include "uvc/descriptor_types.h"

namespace {

using Bytes = std::vector<uint8_t>;

void Append(Bytes& b, std::initializer_list<uint8_t> bytes) {
  b.insert(b.end(), bytes);
}

void AppendLE16(Bytes& b, uint16_t v) {
  b.push_back(static_cast<uint8_t>(v & 0xFF));
  b.push_back(static_cast<uint8_t>(v >> 8));
}

void AppendLE24(Bytes& b, uint32_t v) {
  b.push_back(static_cast<uint8_t>(v & 0xFF));
  b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  b.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
}

void AppendLE32(Bytes& b, uint32_t v) {
  AppendLE16(b, static_cast<uint16_t>(v & 0xFFFF));
  AppendLE16(b, static_cast<uint16_t>(v >> 16));
}

// Returns a complete raw Configuration Descriptor of a synthetic capture
// stick: one UVC function (VideoControl on interface 0, VideoStreaming with
// YUY2 + MJPEG on interface 1, isochronous video endpoint) plus one UAC 1.0
// function (AudioControl on interface 2, AudioStreaming Type-I PCM 48 kHz
// 16-bit stereo on interface 3).
// 返回合成采集卡的完整原始配置描述符：一个 UVC 功能（接口 0 为 VideoControl，
// 接口 1 为 VideoStreaming，含 YUY2 + MJPEG 格式与等时视频端点）与一个 UAC 1.0
// 功能（接口 2 为 AudioControl，接口 3 为 AudioStreaming，48kHz/16 位/立体声
// Type-I PCM）。
Bytes MakeCaptureCardConfig() {
  Bytes body;

  // ---- Video function / 视频功能 ----
  // IAD: Video, interfaces 0..1. / IAD：视频，接口 0..1。
  Append(body, {8, 0x0B, 0x00, 0x02, 0x0E, 0x03, 0x00, 0x00});
  // Interface 0 alt 0: VideoControl. / 接口 0 alt 0：VideoControl。
  Append(body, {9, 0x04, 0x00, 0x00, 0x01, 0x0E, 0x01, 0x00, 0x00});
  // VC_HEADER: UVC 1.1, 48 MHz clock. / VC_HEADER：UVC 1.1，48MHz 时钟。
  Append(body, {13, 0x24, 0x01});
  AppendLE16(body, 0x0110);
  AppendLE16(body, 13 + 18 + 10 + 9); // wTotalLength of VC descriptors. / VC 类描述符总长。
  AppendLE32(body, 48000000);
  Append(body, {0x01, 0x01});
  // Input terminal: camera sensor. / 输入终端：摄像头。
  Append(body, {18, 0x24, 0x02, 0x01});
  AppendLE16(body, 0x0201);
  Append(body, {0x00, 0x00});
  AppendLE16(body, 0);
  AppendLE16(body, 0);
  AppendLE16(body, 0);
  Append(body, {0x03, 0x00, 0x00, 0x00});
  // Processing unit. / 处理单元。
  Append(body, {10, 0x24, 0x05, 0x02, 0x01});
  AppendLE16(body, 0);
  Append(body, {0x02, 0x00, 0x00});
  // Output terminal: USB streaming. / 输出终端：USB 流。
  Append(body, {9, 0x24, 0x03, 0x03});
  AppendLE16(body, 0x0101);
  Append(body, {0x00, 0x02, 0x00});
  // Interrupt IN endpoint of VC. / VC 中断 IN 端点。
  Append(body, {7, 0x05, 0x83, 0x03});
  AppendLE16(body, 8);
  Append(body, {8});

  // Interface 1 alt 0: VideoStreaming descriptors. / 接口 1 alt 0：VideoStreaming 描述符。
  Append(body, {9, 0x04, 0x01, 0x00, 0x00, 0x0E, 0x02, 0x00, 0x00});
  const uint16_t vs_cs_total =
      14 + 26 + 34 + 9 + 30; // VS class descriptors total length. / VS 类描述符总长。
  // VS_INPUT_HEADER: 2 formats, iso IN 0x81, terminal link 3.
  // VS_INPUT_HEADER：2 个格式，等时 IN 端点 0x81，终端链接 3。
  Append(body, {14, 0x24, 0x01, 0x02});
  AppendLE16(body, vs_cs_total);
  Append(body, {0x81, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00});
  // VS_FORMAT_UNCOMPRESSED: YUY2. / 未压缩格式：YUY2。
  Append(body, {26, 0x24, 0x04, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00});
  Append(body, {'Y', 'U', 'Y', '2', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00,
                0x38, 0x9B, 0x71});
  Append(body, {0x00});
  // VS_FRAME_UNCOMPRESSED: 1920x1080, 60/30 fps discrete.
  // 未压缩帧描述符：1920x1080，离散 60/30 fps。
  Append(body, {34, 0x24, 0x05, 0x01, 0x00});
  AppendLE16(body, 1920);
  AppendLE16(body, 1080);
  AppendLE32(body, 1920 * 1080 * 2 * 30); // dwMinBitRate.
  AppendLE32(body, 1920 * 1080 * 2 * 60); // dwMaxBitRate.
  AppendLE32(body, 1920 * 1080 * 2);      // dwMaxVideoFrameBufferSize.
  AppendLE32(body, 166666);               // dwDefaultFrameInterval (60 fps).
  Append(body, {0x02});                   // bFrameIntervalType: 2 discrete. / 2 个离散值。
  AppendLE32(body, 166666);               // 60 fps.
  AppendLE32(body, 333333);               // 30 fps.
  // VS_FORMAT_MJPEG. / MJPEG 格式。
  Append(body, {9, 0x24, 0x06, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00});
  // VS_FRAME_MJPEG: 1920x1080 @ 60 fps. / MJPEG 帧描述符：1920x1080 @ 60fps。
  Append(body, {30, 0x24, 0x07, 0x01, 0x00});
  AppendLE16(body, 1920);
  AppendLE16(body, 1080);
  AppendLE32(body, 1920 * 1080 * 2 * 30);
  AppendLE32(body, 1920 * 1080 * 2 * 60);
  AppendLE32(body, 1920 * 1080 * 2);
  AppendLE32(body, 166666);
  Append(body, {0x01});
  AppendLE32(body, 166666);

  // Interface 1 alt 1: high-bandwidth isochronous video endpoint.
  // 接口 1 alt 1：高带宽等时视频端点。
  Append(body, {9, 0x04, 0x01, 0x01, 0x01, 0x0E, 0x02, 0x00, 0x00});
  Append(body, {7, 0x05, 0x81, 0x05}); // Isochronous, asynchronous. / 等时/异步。
  AppendLE16(body, 0x1400);            // 1024 bytes x (2+1) transactions. / 1024 字节 × 3 事务。
  Append(body, {0x01});

  // ---- Audio function / 音频功能 ----
  // IAD: Audio, interfaces 2..3. / IAD：音频，接口 2..3。
  Append(body, {8, 0x0B, 0x02, 0x02, 0x01, 0x00, 0x00, 0x00});
  // Interface 2 alt 0: AudioControl. / 接口 2 alt 0：AudioControl。
  Append(body, {9, 0x04, 0x02, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00});
  // AC_HEADER: UAC 1.0. / AC_HEADER：UAC 1.0。
  Append(body, {9, 0x24, 0x01});
  AppendLE16(body, 0x0100);
  AppendLE16(body, 9);
  Append(body, {0x01, 0x03});
  // Interface 3 alt 0: AudioStreaming (zero-bandwidth). / 接口 3 alt 0：AudioStreaming（零带宽）。
  Append(body, {9, 0x04, 0x03, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00});
  // AS_GENERAL: PCM. / AS_GENERAL：PCM。
  Append(body, {7, 0x24, 0x01, 0x03, 0x01});
  AppendLE16(body, 0x0001);
  // Interface 3 alt 1: AudioStreaming with data endpoint.
  // 接口 3 alt 1：含数据端点的 AudioStreaming。
  Append(body, {9, 0x04, 0x03, 0x01, 0x01, 0x01, 0x02, 0x00, 0x00});
  // Type I format: 2 ch, 16-bit, 48000 Hz. / Type I 格式：双声道、16 位、48000Hz。
  Append(body, {11, 0x24, 0x02, 0x01, 0x02, 0x02, 0x10, 0x01});
  AppendLE24(body, 48000);
  // Isochronous IN data endpoint: 192 bytes/frame. / 等时 IN 数据端点：每帧 192 字节。
  Append(body, {7, 0x05, 0x82, 0x05});
  AppendLE16(body, 192);
  Append(body, {0x01});
  // CS_ENDPOINT (EP_GENERAL). / 类特定端点（EP_GENERAL）。
  Append(body, {5, 0x25, 0x01, 0x00, 0x00});

  // Standard configuration header. / 标准配置描述符头。
  Bytes config;
  Append(config, {9, 0x02});
  AppendLE16(config, static_cast<uint16_t>(9 + body.size()));
  Append(config, {0x04, 0x01, 0x00, 0x80, 0xFA});
  config.insert(config.end(), body.begin(), body.end());
  return config;
}

// Synthetic 18-byte device descriptor (misc class, IAD protocol).
// 合成 18 字节设备描述符（misc 类，IAD 协议）。
Bytes MakeDeviceDescriptor() {
  Bytes d;
  Append(d, {18, 0x01});
  AppendLE16(d, 0x0200); // bcdUSB 2.0.
  Append(d, {0xEF, 0x02, 0x01, 0x40});
  AppendLE16(d, 0x534D); // idVendor ("MS" ASCII, fixture only / 仅测试夹具).
  AppendLE16(d, 0x2130); // idProduct (fixture only / 仅测试夹具).
  AppendLE16(d, 0x0100);
  Append(d, {0x01, 0x02, 0x00, 0x01});
  return d;
}

}  // namespace

UVC_TEST(ParseCaptureCardConfig) {
  const Bytes config = MakeCaptureCardConfig();
  const Bytes device = MakeDeviceDescriptor();
  uvc::UsbConfigurationDescription parsed;
  const uvc::ParseStatus status = uvc::DescriptorParser::Parse(
      config.data(), config.size(), device.data(), device.size(), &parsed);
  UVC_EXPECT_TRUE(status == uvc::ParseStatus::kOk);

  // Device descriptor fields. / 设备描述符字段。
  UVC_EXPECT_TRUE(parsed.hasDeviceDescriptor);
  UVC_EXPECT_EQ(parsed.idVendor, 0x534D);
  UVC_EXPECT_EQ(parsed.idProduct, 0x2130);
  UVC_EXPECT_EQ(parsed.configTotalLength, static_cast<uint32_t>(config.size()));

  // VideoControl. / VideoControl。
  UVC_EXPECT_TRUE(parsed.hasVideoControl);
  UVC_EXPECT_EQ(parsed.videoControlInterface, 0);
  UVC_EXPECT_EQ(parsed.videoControlClockHz, 48000000u);

  // VideoStreaming. / VideoStreaming。
  UVC_EXPECT_EQ(parsed.videoStreaming.size(), 1u);
  const auto& vs = parsed.videoStreaming[0];
  UVC_EXPECT_EQ(vs.interfaceNumber, 1);
  UVC_EXPECT_TRUE(vs.hasInputHeader);
  UVC_EXPECT_EQ(vs.inputHeaderEndpointAddress, 0x81);
  UVC_EXPECT_EQ(vs.terminalLink, 3);
  UVC_EXPECT_TRUE(vs.IsIsochronous());
  UVC_EXPECT_FALSE(vs.IsBulk());

  // Iso endpoint on alt 1: 1024-byte packets, 2 additional transactions.
  // alt 1 上的等时端点：1024 字节包，2 个附加事务。
  const auto* alt1 = vs.FindAlt(1);
  UVC_EXPECT_TRUE(alt1 != nullptr);
  if (alt1 != nullptr) {
    UVC_EXPECT_TRUE(alt1->hasEndpoint);
    UVC_EXPECT_TRUE(alt1->endpoint.IsDirectionIn());
    UVC_EXPECT_TRUE(alt1->endpoint.IsIsochronous());
    UVC_EXPECT_EQ(alt1->endpoint.MaxPacketSize(), 1024u);
    UVC_EXPECT_EQ(alt1->endpoint.AdditionalTransactions(), 2u);
  }

  // Formats: YUY2 first, MJPEG second. / 格式：先 YUY2 后 MJPEG。
  UVC_EXPECT_EQ(vs.formats.size(), 2u);
  const auto* yuy2 = vs.FindFormat(uvc::VideoFormatKind::kUncompressed);
  UVC_EXPECT_TRUE(yuy2 != nullptr);
  if (yuy2 != nullptr) {
    UVC_EXPECT_TRUE(yuy2->IsYuy2());
    UVC_EXPECT_EQ(yuy2->formatIndex, 1);
    UVC_EXPECT_EQ(yuy2->frames.size(), 1u);
    const auto& frame = yuy2->frames[0];
    UVC_EXPECT_EQ(frame.width, 1920u);
    UVC_EXPECT_EQ(frame.height, 1080u);
    UVC_EXPECT_EQ(frame.maxVideoFrameBufferSize, 1920u * 1080u * 2u);
    UVC_EXPECT_EQ(frame.defaultInterval100ns, 166666u);
    UVC_EXPECT_FALSE(frame.intervals.continuous);
    UVC_EXPECT_EQ(frame.intervals.discrete100ns.size(), 2u);
    if (frame.intervals.discrete100ns.size() == 2) {
      UVC_EXPECT_EQ(frame.intervals.discrete100ns[0], 166666u);
      UVC_EXPECT_EQ(frame.intervals.discrete100ns[1], 333333u);
    }
    // DefaultFps: 10,000,000 / 166,666 ~= 60. / 默认帧率。
    UVC_EXPECT_TRUE(frame.DefaultFps() > 59.5 && frame.DefaultFps() < 60.5);
  }
  const auto* mjpeg = vs.FindFormat(uvc::VideoFormatKind::kMjpeg);
  UVC_EXPECT_TRUE(mjpeg != nullptr);
  if (mjpeg != nullptr) {
    UVC_EXPECT_EQ(mjpeg->formatIndex, 2);
    UVC_EXPECT_EQ(mjpeg->frames.size(), 1u);
    UVC_EXPECT_EQ(mjpeg->frames[0].width, 1920u);
    UVC_EXPECT_EQ(mjpeg->frames[0].height, 1080u);
  }

  // AudioControl + AudioStreaming PCM 48 kHz 16-bit stereo.
  // AudioControl 与 AudioStreaming：48kHz / 16 位 / 立体声 PCM。
  UVC_EXPECT_TRUE(parsed.hasAudioControl);
  UVC_EXPECT_EQ(parsed.audioStreaming.size(), 1u);
  const auto& as = parsed.audioStreaming[0];
  UVC_EXPECT_EQ(as.interfaceNumber, 3);
  UVC_EXPECT_TRUE(as.hasGeneral);
  UVC_EXPECT_TRUE(as.IsPcm());
  UVC_EXPECT_EQ(as.nrChannels, 2);
  UVC_EXPECT_EQ(as.subframeSize, 2);
  UVC_EXPECT_EQ(as.bitResolution, 16);
  UVC_EXPECT_FALSE(as.continuousSampleRate);
  UVC_EXPECT_EQ(as.sampleRatesHz.size(), 1u);
  if (as.sampleRatesHz.size() == 1) {
    UVC_EXPECT_EQ(as.sampleRatesHz[0], 48000u);
  }
  UVC_EXPECT_TRUE(as.hasEndpoint);
  UVC_EXPECT_TRUE(as.endpoint.IsDirectionIn());
  UVC_EXPECT_TRUE(as.endpoint.IsIsochronous());
  UVC_EXPECT_EQ(as.endpoint.MaxPacketSize(), 192u);
}

UVC_TEST(ParseWithoutDeviceDescriptor) {
  const Bytes config = MakeCaptureCardConfig();
  uvc::UsbConfigurationDescription parsed;
  const uvc::ParseStatus status = uvc::DescriptorParser::Parse(config.data(), config.size(), &parsed);
  UVC_EXPECT_TRUE(status == uvc::ParseStatus::kOk);
  UVC_EXPECT_FALSE(parsed.hasDeviceDescriptor);
  UVC_EXPECT_EQ(parsed.idVendor, 0);
  UVC_EXPECT_EQ(parsed.videoStreaming.size(), 1u);
}

UVC_TEST(RejectsTruncatedConfig) {
  Bytes config = MakeCaptureCardConfig();
  uvc::UsbConfigurationDescription parsed;
  // Cut the blob mid-descriptor: the chain must not be walked past the end.
  // 在描述符中间截断：遍历不得越过缓冲区末尾。
  UVC_EXPECT_TRUE(uvc::DescriptorParser::Parse(config.data(), config.size() - 5, &parsed) ==
                uvc::ParseStatus::kTruncated);
  // wTotalLength larger than the provided buffer. / wTotalLength 超出提供的缓冲。
  config[2] = 0xFF;
  config[3] = 0xFF;
  UVC_EXPECT_TRUE(uvc::DescriptorParser::Parse(config.data(), config.size(), &parsed) ==
                uvc::ParseStatus::kTruncated);
  // Too-short input. / 输入过短。
  UVC_EXPECT_TRUE(uvc::DescriptorParser::Parse(config.data(), 8, &parsed) ==
                uvc::ParseStatus::kTruncated);
}

UVC_TEST(RejectsMalformedConfig) {
  Bytes config = MakeCaptureCardConfig();
  uvc::UsbConfigurationDescription parsed;
  // Zero bLength inside the chain: walk must abort, not loop forever.
  // 链中 bLength 为 0：遍历必须中止，不得死循环。
  config[9] = 0;
  UVC_EXPECT_TRUE(uvc::DescriptorParser::Parse(config.data(), config.size(), &parsed) ==
                uvc::ParseStatus::kMalformed);
  // Wrong descriptor type at offset 0. / 起始描述符类型错误。
  Bytes bad = MakeCaptureCardConfig();
  bad[1] = 0x04;
  UVC_EXPECT_TRUE(uvc::DescriptorParser::Parse(bad.data(), bad.size(), &parsed) ==
                uvc::ParseStatus::kMalformed);
}

UVC_TEST(GuidHelpers) {
  UVC_EXPECT_TRUE(uvc::IsYuy2Guid(uvc::kGuidYuy2));
  UVC_EXPECT_EQ(uvc::GuidToString(uvc::kGuidYuy2),
                std::string("32595559-0000-0010-8000-00aa00389b71"));
}
