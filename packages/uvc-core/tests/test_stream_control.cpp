// Tests for UVC Probe/Commit codec and StreamSelector.
// UVC Probe/Commit 编解码与 StreamSelector 单元测试。

#include "test_util.h"
#include "uvc/descriptor_parser.h"
#include "uvc/stream_control.h"

namespace {

using Bytes = std::vector<uint8_t>;

void PushLE16(Bytes* out, uint16_t v) {
  out->push_back(static_cast<uint8_t>(v & 0xFF));
  out->push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void PushLE24(Bytes* out, uint32_t v) {
  out->push_back(static_cast<uint8_t>(v & 0xFF));
  out->push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  out->push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
}

void PushLE32(Bytes* out, uint32_t v) {
  out->push_back(static_cast<uint8_t>(v & 0xFF));
  out->push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  out->push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
  out->push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

// Builds a synthetic MS2130-like config with configurable YUY2 1080p interval
// (e.g. 166666 for USB 3.0 60fps or 2000000 for USB 2.0 5fps).
// 构造类似 MS2130 的测试配置描述符，可指定 YUY2 1080p 帧间隔以模拟 USB 3.0 / 2.0。
Bytes BuildCaptureConfig(uint32_t yuy2_1080p_interval) {
  Bytes d;
  d.insert(d.end(), {9, 0x02, 0, 0, 4, 1, 0, 0x80, 250});

  // VC interface.
  d.insert(d.end(), {9, 0x04, 0, 0, 0, 0x0E, 0x01, 0, 0});
  Bytes vc{13, 0x24, 0x01, 0x00, 0x01, 13, 0};
  PushLE32(&vc, 48000000);
  vc.push_back(1);
  vc.push_back(1);
  d.insert(d.end(), vc.begin(), vc.end());

  // VS interface alt 0.
  d.insert(d.end(), {9, 0x04, 1, 0, 0, 0x0E, 0x02, 0, 0});
  Bytes vs_in{14, 0x24, 0x01, 2, 0, 0, 0x81, 0, 1, 0, 0, 0, 1, 0};
  d.insert(d.end(), vs_in.begin(), vs_in.end());

  // Format 1: YUY2.
  Bytes fmt_yuy2{27, 0x24, 0x04, 1, 1};
  // Unused 4 bytes before GUID offset 9.
  // Layout in descriptor_parser: guid at offset 9..24.
  fmt_yuy2.resize(9, 0);
  fmt_yuy2[0] = 27;
  fmt_yuy2[1] = 0x24;
  fmt_yuy2[2] = 0x04;
  fmt_yuy2[3] = 1;
  fmt_yuy2[4] = 1;
  fmt_yuy2.insert(fmt_yuy2.end(), uvc::kGuidYuy2.begin(), uvc::kGuidYuy2.end());
  fmt_yuy2.push_back(16); // bBitsPerPixel
  fmt_yuy2.push_back(1);  // bDefaultFrameIndex
  d.insert(d.end(), fmt_yuy2.begin(), fmt_yuy2.end());

  // Frame 1 for YUY2: 1920x1080.
  Bytes f1{30, 0x24, 0x05, 1, 0};
  PushLE16(&f1, 1920);
  PushLE16(&f1, 1080);
  PushLE32(&f1, 1000000);
  PushLE32(&f1, 200000000);
  PushLE32(&f1, 1920u * 1080u * 2u);
  PushLE32(&f1, yuy2_1080p_interval);
  f1.push_back(1); // 1 discrete interval
  PushLE32(&f1, yuy2_1080p_interval);
  d.insert(d.end(), f1.begin(), f1.end());

  // Format 2: MJPEG.
  d.insert(d.end(), {11, 0x24, 0x06, 2, 1, 0, 1, 0, 0, 0, 0});

  // Frame 1 for MJPEG: 1920x1080 @ 60fps & 30fps.
  Bytes f2{34, 0x24, 0x07, 1, 0};
  PushLE16(&f2, 1920);
  PushLE16(&f2, 1080);
  PushLE32(&f2, 1000000);
  PushLE32(&f2, 100000000);
  PushLE32(&f2, 1920u * 1080u * 2u);
  PushLE32(&f2, 166666);
  f2.push_back(2);
  PushLE32(&f2, 166666);
  PushLE32(&f2, 333333);
  d.insert(d.end(), f2.begin(), f2.end());

  // Alt 1: ISO 1024 bytes.
  d.insert(d.end(), {9, 0x04, 1, 1, 1, 0x0E, 0x02, 0, 0});
  Bytes ep1{7, 0x05, 0x81, 0x05};
  PushLE16(&ep1, 1024);
  ep1.push_back(1);
  d.insert(d.end(), ep1.begin(), ep1.end());

  // Alt 2: ISO 3x1024 = 3072 bytes (0x1400: 1024 | (2 << 11)).
  d.insert(d.end(), {9, 0x04, 1, 2, 1, 0x0E, 0x02, 0, 0});
  Bytes ep2{7, 0x05, 0x81, 0x05};
  PushLE16(&ep2, 0x1400);
  ep2.push_back(1);
  d.insert(d.end(), ep2.begin(), ep2.end());

  // AS interface alt 0 & alt 1 (48kHz 16-bit stereo).
  d.insert(d.end(), {9, 0x04, 3, 0, 0, 0x01, 0x02, 0, 0});
  d.insert(d.end(), {9, 0x04, 3, 1, 1, 0x01, 0x02, 0, 0});
  Bytes as_gen{7, 0x24, 0x01, 2, 1};
  PushLE16(&as_gen, 0x0001);
  d.insert(d.end(), as_gen.begin(), as_gen.end());

  Bytes as_fmt{11, 0x24, 0x02, 0x01, 2, 2, 16, 1};
  PushLE24(&as_fmt, 48000);
  d.insert(d.end(), as_fmt.begin(), as_fmt.end());

  Bytes ep_aud{7, 0x05, 0x82, 0x05};
  PushLE16(&ep_aud, 256);
  ep_aud.push_back(1);
  d.insert(d.end(), ep_aud.begin(), ep_aud.end());

  // Patch wTotalLength.
  d[2] = static_cast<uint8_t>(d.size() & 0xFF);
  d[3] = static_cast<uint8_t>((d.size() >> 8) & 0xFF);
  return d;
}

}  // namespace

UVC_TEST(StreamControlEncodeDecodeRoundTrip) {
  uvc::StreamControlBlock in;
  in.bmHint = 0x0001;
  in.bFormatIndex = 2;
  in.bFrameIndex = 1;
  in.dwFrameInterval = 166666;
  in.dwMaxVideoFrameSize = 4147200;
  in.dwMaxPayloadTransferSize = 3072;
  in.dwClockFrequency = 48000000;
  in.bmFramingInfo = 0x03;
  in.wireLength = uvc::kStreamControlSizeUvc11;

  uint8_t buf[64]{};
  const size_t written = uvc::EncodeStreamControl(in, buf, sizeof(buf));
  UVC_EXPECT_EQ(written, uvc::kStreamControlSizeUvc11);

  uvc::StreamControlBlock out;
  UVC_EXPECT_TRUE(uvc::DecodeStreamControl(buf, written, &out));
  UVC_EXPECT_EQ(out.bFormatIndex, 2u);
  UVC_EXPECT_EQ(out.bFrameIndex, 1u);
  UVC_EXPECT_EQ(out.dwFrameInterval, 166666u);
  UVC_EXPECT_EQ(out.dwMaxVideoFrameSize, 4147200u);
  UVC_EXPECT_EQ(out.dwMaxPayloadTransferSize, 3072u);
  UVC_EXPECT_EQ(out.dwClockFrequency, 48000000u);
  UVC_EXPECT_EQ(out.bmFramingInfo, 0x03u);

  // Rejects short buffers. / 拒绝过短缓冲区。
  UVC_EXPECT_FALSE(uvc::DecodeStreamControl(buf, 25, &out));
  UVC_EXPECT_EQ(uvc::EncodeStreamControl(in, buf, 10), 0u);
}

UVC_TEST(SelectorPrefersYuy2OnUsb3AndFallsBackToMjpegOnUsb2) {
  // USB 3.0 case: YUY2 supports 60fps -> pick YUY2.
  // USB 3.0 场景：YUY2 支持 60fps -> 优先选 YUY2。
  const Bytes usb3_cfg = BuildCaptureConfig(166666);
  uvc::UsbConfigurationDescription parsed3;
  UVC_EXPECT_EQ(uvc::DescriptorParser::Parse(usb3_cfg.data(), usb3_cfg.size(), &parsed3),
                uvc::ParseStatus::kOk);

  const uvc::VideoSelection sel3 = uvc::StreamSelector::SelectVideoStream(parsed3);
  UVC_EXPECT_TRUE(sel3.valid);
  UVC_EXPECT_TRUE(sel3.isYuy2);
  UVC_EXPECT_EQ(sel3.width, 1920u);
  UVC_EXPECT_EQ(sel3.height, 1080u);
  UVC_EXPECT_EQ(sel3.expectedFrameBytes, 1920u * 1080u * 2u);

  // USB 2.0 case: YUY2 is capped at 5fps (2000000 * 100ns) -> pick MJPEG 60fps.
  // USB 2.0 场景：YUY2 仅 5fps -> 自动回退到 MJPEG 60fps。
  const Bytes usb2_cfg = BuildCaptureConfig(2000000);
  uvc::UsbConfigurationDescription parsed2;
  UVC_EXPECT_EQ(uvc::DescriptorParser::Parse(usb2_cfg.data(), usb2_cfg.size(), &parsed2),
                uvc::ParseStatus::kOk);

  const uvc::VideoSelection sel2 = uvc::StreamSelector::SelectVideoStream(parsed2);
  UVC_EXPECT_TRUE(sel2.valid);
  UVC_EXPECT_FALSE(sel2.isYuy2);
  UVC_EXPECT_EQ(sel2.formatKind, uvc::VideoFormatKind::kMjpeg);
  UVC_EXPECT_EQ(sel2.frameInterval100ns, 166666u);
  UVC_EXPECT_EQ(sel2.expectedFrameBytes, 0u);

  // AltSetting selection: 1024 fits alt 1; 2048 picks alt 2 (3072 bytes).
  // 备用设置选择：1024 选 alt 1；2048 选 alt 2（3072 字节）。
  const auto alt1 = uvc::StreamSelector::SelectAltSetting(parsed3.videoStreaming[0], 1024);
  UVC_EXPECT_TRUE(alt1.valid);
  UVC_EXPECT_EQ(alt1.altSetting, 1u);

  const auto alt2 = uvc::StreamSelector::SelectAltSetting(parsed3.videoStreaming[0], 2048);
  UVC_EXPECT_TRUE(alt2.valid);
  UVC_EXPECT_EQ(alt2.altSetting, 2u);
  UVC_EXPECT_EQ(alt2.bandwidthPerMicroframe, 3072u);

  // Audio selection: 48 kHz, 16-bit stereo.
  // 音频选择：48 kHz、16 位双声道。
  const auto aud = uvc::StreamSelector::SelectAudioStream(parsed3, 48000);
  UVC_EXPECT_TRUE(aud.valid);
  UVC_EXPECT_EQ(aud.interfaceNumber, 3u);
  UVC_EXPECT_EQ(aud.altSetting, 1u);
  UVC_EXPECT_EQ(aud.sampleRateHz, 48000u);
  UVC_EXPECT_EQ(aud.channels, 2u);
  UVC_EXPECT_EQ(aud.bitResolution, 16u);

  uint8_t rate_bytes[3]{};
  uvc::EncodeUacSampleRate(aud.sampleRateHz, rate_bytes);
  UVC_EXPECT_EQ(uvc::ReadLE24(rate_bytes), 48000u);
}
