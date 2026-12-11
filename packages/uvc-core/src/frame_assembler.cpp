// UVC payload header parsing and frame assembly implementation.
// UVC 载荷头解析与拼帧实现。

#include "uvc/frame_assembler.h"

#include <cstdlib>
#include <cstring>

#include "uvc/descriptor_types.h"

namespace uvc {
namespace {

// bmHeaderInfo bit masks. / bmHeaderInfo 位掩码。
constexpr uint8_t kBitFid = 0x01;    // Frame ID toggle. / 帧序号翻转位。
constexpr uint8_t kBitEof = 0x02;    // End of frame. / 帧结束位。
constexpr uint8_t kBitPts = 0x04;    // PTS present. / 含 PTS。
constexpr uint8_t kBitScr = 0x08;    // SCR present. / 含 SCR。
constexpr uint8_t kBitErr = 0x40;    // Error indicator. / 错误指示位。

constexpr size_t kHeaderBaseSize = 2; // bHeaderLength + bmHeaderInfo. / 基础头长度。
constexpr size_t kPtsSize = 4;        // dwPresentationTime. / PTS 字段长度。
constexpr size_t kScrSize = 6;        // Source clock reference. / SCR 字段长度。
constexpr size_t kMaxHeaderSize = 12; // Base + PTS + SCR. / 最大载荷头长度。

}  // namespace

FrameAssembler::~FrameAssembler() {
  if (buffer_ != nullptr) {
    std::free(buffer_);
    buffer_ = nullptr;
  }
  buffer_capacity_ = 0;
}

void FrameAssembler::Configure(const AssemblerConfig& config) {
  // Control-thread only: (re)allocates the staging buffer and resets state.
  // 仅限控制线程：重新分配暂存缓冲并复位状态。
  if (buffer_ != nullptr) {
    std::free(buffer_);
    buffer_ = nullptr;
  }
  buffer_capacity_ = 0;
  if (config.maxFrameBytes > 0) {
    buffer_ = static_cast<uint8_t*>(std::malloc(config.maxFrameBytes));
    if (buffer_ != nullptr) {
      buffer_capacity_ = config.maxFrameBytes;
    }
  }
  format_ = config.format;
  expected_frame_bytes_ = config.expectedFrameBytes;
  configured_ = buffer_capacity_ > 0;
  Reset();
}

void FrameAssembler::Reset() {
  frame_open_ = false;
  have_fid_ = false;
  last_fid_ = 0;
  corrupted_ = false;
  size_ = 0;
  frame_pts_ = 0;
  frame_has_pts_ = false;
}

void FrameAssembler::DropFrame() {
  ++frames_dropped_;
  frame_open_ = false;
  corrupted_ = false;
  size_ = 0;
  frame_pts_ = 0;
  frame_has_pts_ = false;
}

bool FrameAssembler::ValidateFrame() const {
  // EOS validation, never called on hot-path allocation. / 帧尾校验（热路径，零分配）。
  if (format_ == VideoFrameFormat::kMjpeg) {
    // MJPEG: require SOI (0xFFD8) at the start and EOI (0xFFD9) at the end.
    // MJPEG：要求起始 SOI（0xFFD8）与结尾 EOI（0xFFD9）。
    return size_ >= 4 && buffer_[0] == 0xFF && buffer_[1] == 0xD8 &&
           buffer_[size_ - 2] == 0xFF && buffer_[size_ - 1] == 0xD9;
  }
  // YUY2: exact fixed byte length. / YUY2：精确的定长字节数。
  return expected_frame_bytes_ > 0 && size_ == expected_frame_bytes_;
}

FeedResult FrameAssembler::Feed(const uint8_t* packet, size_t packet_size, void* ctx,
                                FrameCallback callback) {
  if (!configured_ || packet == nullptr) {
    return FeedResult::kNeedMoreData;
  }
  if (packet_size == 0) {
    // Zero-length packets are legal padding (e.g. isochronous).
    // 零长度包是合法的填充包（如等时传输）。
    return FeedResult::kNeedMoreData;
  }

  const uint8_t header_length = packet[0];
  const uint8_t header_info = packet_size > 1 ? packet[1] : 0;

  // Malformed payload header: the whole pending frame becomes untrustworthy
  // and is dropped immediately; the packet itself is ignored.
  // 载荷头非法：整个进行中的帧不可信，立即丢弃；该包本身被忽略。
  if (header_length < kHeaderBaseSize || header_length > kMaxHeaderSize ||
      header_length > packet_size) {
    if (frame_open_ && size_ > 0) {
      DropFrame();
      return FeedResult::kFrameDropped;
    }
    if (frame_open_) {
      DropFrame();
    }
    return FeedResult::kNeedMoreData;
  }

  const bool fid = (header_info & kBitFid) != 0;
  const bool eof = (header_info & kBitEof) != 0;
  const bool has_err = (header_info & kBitErr) != 0;
  const bool has_pts = (header_info & kBitPts) != 0;
  const bool has_scr = (header_info & kBitScr) != 0;

  // Header sanity for the optional fields actually claimed by bmHeaderInfo.
  // 对 bmHeaderInfo 声明的可选字段做头长校验。
  const size_t needed = kHeaderBaseSize + (has_pts ? kPtsSize : 0) + (has_scr ? kScrSize : 0);
  if (header_length < needed) {
    if (frame_open_) {
      DropFrame();
      return FeedResult::kFrameDropped;
    }
    return FeedResult::kNeedMoreData;
  }

  // FID toggle: a change marks the start of a new frame; a previous
  // incomplete frame (no EOF seen) is dropped.
  // FID 翻转：变化即新帧开始；此前未收到 EOF 的残缺帧被丢弃。
  const bool is_new_frame = !have_fid_ || fid != (last_fid_ != 0);
  if (!have_fid_ || is_new_frame) {
    if (have_fid_ && frame_open_) {
      // Previous frame ended without EOF: incomplete, drop it.
      // 上一帧未收到 EOF 即结束：残缺帧，丢弃。
      DropFrame();
    }
    frame_open_ = true;
    have_fid_ = true;
    last_fid_ = fid ? 1 : 0;
    corrupted_ = false;
    size_ = 0;
    frame_has_pts_ = false;
    frame_pts_ = 0;
  } else if (!frame_open_) {
    // Trailing packet with the same FID after EOF/drop: ignore until FID flips.
    // EOF 或丢弃后收到同 FID 的冗余尾包：忽略，等待 FID 翻转开启新帧。
    return FeedResult::kNeedMoreData;
  }

  if (has_err) {
    // ERR bit: keep consuming packets but never emit this frame.
    // ERR 位：继续消费包，但本帧永不输出。
    corrupted_ = true;
  }
  if (has_pts) {
    // dwPresentationTime directly follows bmHeaderInfo (offset 2).
    // dwPresentationTime 紧跟 bmHeaderInfo（偏移 2）。
    frame_pts_ = ReadLE32(packet + 2);
    frame_has_pts_ = true;
  }

  // Append payload bytes after the header; overflow marks the frame corrupted
  // instead of writing out of bounds.
  // 追加载荷头之后的数据；超出容量时标记帧损坏而非越界写入。
  const size_t data_size = packet_size - header_length;
  if (data_size > 0) {
    if (data_size > buffer_capacity_ - size_) {
      corrupted_ = true;
    } else {
      std::memcpy(buffer_ + size_, packet + header_length, data_size);
      size_ += data_size;
    }
  }

  if (eof) {
    if (!corrupted_ && ValidateFrame()) {
      // Complete, validated frame: emit via callback, then reuse the buffer.
      // 完整且通过校验：经回调输出，随后复用缓冲。
      ++frames_emitted_;
      if (callback != nullptr) {
        callback(ctx, buffer_, size_, frame_pts_, frame_has_pts_);
      }
      frame_open_ = false;
      corrupted_ = false;
      size_ = 0;
      frame_has_pts_ = false;
      return FeedResult::kFrameEmitted;
    }
    // EOF but corrupted / invalid: drop. / 收到 EOF 但已损坏/校验失败：丢弃。
    DropFrame();
    return FeedResult::kFrameDropped;
  }
  return FeedResult::kNeedMoreData;
}

}  // namespace uvc
