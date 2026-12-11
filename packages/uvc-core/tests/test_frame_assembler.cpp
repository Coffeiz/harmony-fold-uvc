// FrameAssembler unit tests: synthetic UVC payloads (payload header + data)
// are fed packet-by-packet; emission, PTS capture, FID/EOF/ERR handling,
// overflow protection and drop accounting are verified.
// FrameAssembler 单元测试：逐包输入合成的 UVC 载荷（载荷头 + 数据），校验帧输出、
// PTS 捕获、FID/EOF/ERR 处理、溢出保护与丢弃计数。

#include <cstdint>
#include <cstring>
#include <vector>

#include "test_util.h"
#include "uvc/frame_assembler.h"

namespace {

using Bytes = std::vector<uint8_t>;

void AppendLE32(Bytes& b, uint32_t v) {
  b.push_back(static_cast<uint8_t>(v & 0xFF));
  b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  b.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
  b.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

// Captures frames emitted by the assembler callback.
// 记录拼帧器回调输出的帧。
struct Captured {
  int calls = 0;
  size_t size = 0;
  uint32_t pts = 0;
  bool has_pts = false;
  Bytes bytes;
};

void OnFrame(void* ctx, const uint8_t* frame, size_t size, uint32_t pts, bool has_pts) {
  auto* captured = static_cast<Captured*>(ctx);
  ++captured->calls;
  captured->size = size;
  captured->pts = pts;
  captured->has_pts = has_pts;
  captured->bytes.assign(frame, frame + size);
}

// Builds one UVC packet: payload header (bHeaderLength, bmHeaderInfo, optional
// PTS/SCR) followed by payload bytes.
// 构造一个 UVC 包：载荷头（bHeaderLength、bmHeaderInfo、可选 PTS/SCR）+ 载荷。
Bytes MakePacket(bool fid, bool eof, bool err, const Bytes& data, bool with_pts = false,
                 uint32_t pts = 0, bool with_scr = false) {
  Bytes packet;
  const size_t header_len = 2 + (with_pts ? 4 : 0) + (with_scr ? 6 : 0);
  packet.push_back(static_cast<uint8_t>(header_len));
  uint8_t info = 0;
  if (fid) {
    info |= 0x01;
  }
  if (eof) {
    info |= 0x02;
  }
  if (with_pts) {
    info |= 0x04;
  }
  if (with_scr) {
    info |= 0x08;
  }
  if (err) {
    info |= 0x40;
  }
  packet.push_back(info);
  if (with_pts) {
    AppendLE32(packet, pts);
  }
  if (with_scr) {
    packet.insert(packet.end(), 6, 0x00);
  }
  packet.insert(packet.end(), data.begin(), data.end());
  return packet;
}

Bytes TestJpegFrame() {
  // Minimal well-formed JPEG envelope: SOI + payload + EOI.
  // 最小合法 JPEG 封装：SOI + 数据 + EOI。
  return Bytes{0xFF, 0xD8, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A,
               0xFF, 0xD9};
}

}  // namespace

UVC_TEST(MjpegFrameSplitAcrossPackets) {
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig config;
  config.format = uvc::VideoFrameFormat::kMjpeg;
  config.maxFrameBytes = 4096;
  config.expectedFrameBytes = 0;
  assembler.Configure(config);
  UVC_EXPECT_TRUE(assembler.IsConfigured());

  const Bytes frame = TestJpegFrame();
  Captured captured;

  // 14-byte frame across 3 packets; first carries PTS (12-byte header with
  // PTS+SCR, the common MS2130-style layout).
  // 14 字节帧拆为 3 包；首包带 PTS（含 PTS+SCR 的 12 字节头，MS2130 常见布局）。
  Bytes p1(frame.begin(), frame.begin() + 4);
  Bytes p2(frame.begin() + 4, frame.begin() + 8);
  Bytes p3(frame.begin() + 8, frame.end());
  // First packet: 12-byte payload header (bmHeaderInfo + PTS + SCR) + 4 payload
  // bytes. Feed exactly packet.size() — a wrong length would read past the
  // buffer.
  // 首包：12 字节载荷头（bmHeaderInfo + PTS + SCR）+ 4 字节载荷。必须恰好传入
  // packet.size() —— 长度错误会越界读取。
  const Bytes pkt1 = MakePacket(false, false, false, p1, true, 12345, true);
  UVC_EXPECT_EQ(
      assembler.Feed(pkt1.data(), pkt1.size(), &captured, OnFrame),
      uvc::FeedResult::kNeedMoreData);
  UVC_EXPECT_EQ(
      assembler.Feed(MakePacket(false, false, false, p2).data(), 6, &captured, OnFrame),
      uvc::FeedResult::kNeedMoreData);
  UVC_EXPECT_EQ(
      assembler.Feed(MakePacket(false, true, false, p3).data(), 8, &captured, OnFrame),
      uvc::FeedResult::kFrameEmitted);

  UVC_EXPECT_EQ(captured.calls, 1);
  UVC_EXPECT_EQ(captured.size, frame.size());
  UVC_EXPECT_EQ(captured.bytes, frame);
  UVC_EXPECT_TRUE(captured.has_pts);
  UVC_EXPECT_EQ(captured.pts, 12345u);
  UVC_EXPECT_EQ(assembler.FramesEmitted(), 1u);
  UVC_EXPECT_EQ(assembler.FramesDropped(), 0u);
}

UVC_TEST(MjpegErrorBitDropsFrame) {
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig config;
  config.format = uvc::VideoFrameFormat::kMjpeg;
  config.maxFrameBytes = 4096;
  assembler.Configure(config);

  const Bytes frame = TestJpegFrame();
  Captured captured;
  Bytes p1(frame.begin(), frame.begin() + 7);
  Bytes p2(frame.begin() + 7, frame.end());
  assembler.Feed(MakePacket(true, false, false, p1).data(), 9, &captured, OnFrame);
  // ERR bit set on the final packet: the frame must be dropped.
  // 最后一包置 ERR 位：该帧必须被丢弃。
  UVC_EXPECT_EQ(
      assembler.Feed(MakePacket(true, true, true, p2).data(), 9, &captured, OnFrame),
      uvc::FeedResult::kFrameDropped);
  UVC_EXPECT_EQ(captured.calls, 0);
  UVC_EXPECT_EQ(assembler.FramesDropped(), 1u);
  UVC_EXPECT_EQ(assembler.FramesEmitted(), 0u);
}

UVC_TEST(Yuy2FixedLengthFrames) {
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig config;
  config.format = uvc::VideoFrameFormat::kYuy2;
  config.maxFrameBytes = 64;
  config.expectedFrameBytes = 16; // 4x2 pixels. / 4x2 像素。
  assembler.Configure(config);

  const Bytes frame_a(16, 0xAB);
  const Bytes frame_b(16, 0xCD);
  Captured captured;

  // Frame A: FID 0. / 帧 A：FID 0。
  assembler.Feed(MakePacket(false, true, false, frame_a).data(), 18, &captured, OnFrame);
  UVC_EXPECT_EQ(captured.calls, 1);
  UVC_EXPECT_EQ(captured.bytes, frame_a);

  // Frame B: FID 1. / 帧 B：FID 1。
  assembler.Feed(MakePacket(true, true, false, frame_b).data(), 18, &captured, OnFrame);
  UVC_EXPECT_EQ(captured.calls, 2);
  UVC_EXPECT_EQ(captured.bytes, frame_b);
  UVC_EXPECT_EQ(assembler.FramesEmitted(), 2u);
  UVC_EXPECT_EQ(assembler.FramesDropped(), 0u);

  // Wrong-size frame: must be dropped, never emitted.
  // 字节数不符的帧：必须丢弃，绝不输出。
  const Bytes wrong(10, 0x11);
  UVC_EXPECT_EQ(
      assembler.Feed(MakePacket(false, true, false, wrong).data(), 12, &captured, OnFrame),
      uvc::FeedResult::kFrameDropped);
  UVC_EXPECT_EQ(captured.calls, 2);
  UVC_EXPECT_EQ(assembler.FramesDropped(), 1u);
}

UVC_TEST(FidToggleWithoutEofDropsIncompleteFrame) {
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig config;
  config.format = uvc::VideoFrameFormat::kYuy2;
  config.maxFrameBytes = 64;
  config.expectedFrameBytes = 16;
  assembler.Configure(config);

  Captured captured;
  const Bytes partial(8, 0x55);
  const Bytes full(16, 0x66);
  // Frame A starts (FID 0) but never sees EOF.
  // 帧 A 开始（FID 0）但从未收到 EOF。
  assembler.Feed(MakePacket(false, false, false, partial).data(), 10, &captured, OnFrame);
  // FID toggles to 1: the incomplete frame A is dropped; frame B completes.
  // FID 翻转为 1：残缺的帧 A 被丢弃；帧 B 正常完成。
  UVC_EXPECT_EQ(
      assembler.Feed(MakePacket(true, true, false, full).data(), 18, &captured, OnFrame),
      uvc::FeedResult::kFrameEmitted);
  UVC_EXPECT_EQ(captured.calls, 1);
  UVC_EXPECT_EQ(captured.size, 16u);
  UVC_EXPECT_EQ(assembler.FramesDropped(), 1u);
  UVC_EXPECT_EQ(assembler.FramesEmitted(), 1u);
}

UVC_TEST(OverflowNeverWritesOutOfBounds) {
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig config;
  config.format = uvc::VideoFrameFormat::kYuy2;
  config.maxFrameBytes = 8; // Deliberately tiny staging buffer. / 故意极小的暂存缓冲。
  config.expectedFrameBytes = 16;
  assembler.Configure(config);

  Captured captured;
  const Bytes big(16, 0x77);
  UVC_EXPECT_EQ(
      assembler.Feed(MakePacket(false, true, false, big).data(), 18, &captured, OnFrame),
      uvc::FeedResult::kFrameDropped);
  UVC_EXPECT_EQ(captured.calls, 0);
  UVC_EXPECT_EQ(assembler.FramesDropped(), 1u);
}

UVC_TEST(MalformedHeaderDropsPendingFrame) {
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig config;
  config.format = uvc::VideoFrameFormat::kYuy2;
  config.maxFrameBytes = 64;
  config.expectedFrameBytes = 16;
  assembler.Configure(config);

  Captured captured;
  const Bytes partial(8, 0x88);
  assembler.Feed(MakePacket(false, false, false, partial).data(), 10, &captured, OnFrame);

  // Header claims 12 bytes but the packet is only 2: malformed, the pending
  // frame must be dropped and no bytes may be consumed as payload.
  // 头声明 12 字节但包仅 2 字节：非法，进行中的帧必须丢弃且不得把任何字节当作
  // 载荷消费。
  const Bytes malformed{12, 0x00};
  UVC_EXPECT_EQ(assembler.Feed(malformed.data(), malformed.size(), &captured, OnFrame),
                uvc::FeedResult::kFrameDropped);
  UVC_EXPECT_EQ(captured.calls, 0);
  UVC_EXPECT_EQ(assembler.FramesDropped(), 1u);
}

UVC_TEST(ZeroLengthAndUnconfiguredBehavior) {
  uvc::FrameAssembler assembler;
  // Not configured yet: all feeds are no-ops. / 尚未配置：所有输入均为空操作。
  Captured captured;
  const Bytes anything{0xFF, 0xD8, 0xFF, 0xD9};
  UVC_EXPECT_EQ(assembler.Feed(anything.data(), anything.size(), &captured, OnFrame),
                uvc::FeedResult::kNeedMoreData);

  uvc::AssemblerConfig config;
  config.format = uvc::VideoFrameFormat::kMjpeg;
  config.maxFrameBytes = 64;
  assembler.Configure(config);
  // Zero-length packets are padding. / 零长度包视为填充。
  UVC_EXPECT_EQ(assembler.Feed(nullptr, 0, &captured, OnFrame),
                uvc::FeedResult::kNeedMoreData);
  // Header-only packets carry no data. / 仅含载荷头的包无数据。
  const Bytes header_only{2, 0x01};
  UVC_EXPECT_EQ(assembler.Feed(header_only.data(), header_only.size(), &captured, OnFrame),
                uvc::FeedResult::kNeedMoreData);
  UVC_EXPECT_EQ(assembler.FramesEmitted(), 0u);
}

UVC_TEST(ResetClearsInProgressFrame) {
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig config;
  config.format = uvc::VideoFrameFormat::kYuy2;
  config.maxFrameBytes = 64;
  config.expectedFrameBytes = 16;
  assembler.Configure(config);

  Captured captured;
  const Bytes partial(8, 0x99);
  assembler.Feed(MakePacket(false, false, false, partial).data(), 10, &captured, OnFrame);
  assembler.Reset();

  // After Reset a fresh complete frame must assemble cleanly.
  // Reset 之后新的完整帧应能正常拼装。
  const Bytes full(16, 0xAA);
  UVC_EXPECT_EQ(
      assembler.Feed(MakePacket(false, true, false, full).data(), 18, &captured, OnFrame),
      uvc::FeedResult::kFrameEmitted);
  UVC_EXPECT_EQ(captured.bytes, full);
}

UVC_TEST(TrailingSameFidAfterEofIsIgnored) {
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig config;
  config.format = uvc::VideoFrameFormat::kYuy2;
  config.maxFrameBytes = 64;
  config.expectedFrameBytes = 16;
  assembler.Configure(config);

  Captured captured;
  const Bytes frame_a(16, 0x11);
  const Bytes trailing(4, 0xEE);
  const Bytes frame_b(16, 0x22);

  // Frame A completes with FID 0 and EOF. / 帧 A 以 FID 0 与 EOF 完成。
  UVC_EXPECT_EQ(
      assembler.Feed(MakePacket(false, true, false, frame_a).data(), 18, &captured, OnFrame),
      uvc::FeedResult::kFrameEmitted);

  // Trailing packet with same FID 0 must be ignored, not buffered into Frame B.
  // 随后同 FID 0 的冗余尾包必须被忽略，不得混入下一帧。
  UVC_EXPECT_EQ(
      assembler.Feed(MakePacket(false, false, false, trailing).data(), 6, &captured, OnFrame),
      uvc::FeedResult::kNeedMoreData);

  // Frame B (FID 1) assembles cleanly with exact expected bytes.
  // 帧 B（FID 1）以精确的期望字节数正常拼装。
  UVC_EXPECT_EQ(
      assembler.Feed(MakePacket(true, true, false, frame_b).data(), 18, &captured, OnFrame),
      uvc::FeedResult::kFrameEmitted);
  UVC_EXPECT_EQ(captured.calls, 2);
  UVC_EXPECT_EQ(captured.bytes, frame_b);
  UVC_EXPECT_EQ(assembler.FramesDropped(), 0u);
}
