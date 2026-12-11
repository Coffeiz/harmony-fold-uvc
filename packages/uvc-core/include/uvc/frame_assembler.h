// UVC payload header parsing and per-frame assembly. / UVC 载荷头解析与逐帧拼帧。
//
// The assembler consumes USB packets (isochronous or bulk, each starting with
// a UVC payload header) and reassembles complete video frames in a
// pre-allocated staging buffer. It is designed for a real-time USB callback
// thread: `Feed()` never allocates, never locks and never calls out except
// through the plain function-pointer callback, so it can be used inside a
// raw USB transfer callback (project red line: lock-free USB thread).
// 拼帧器消费 USB 包（等时或批量，每个包以 UVC 载荷头开始），在预分配的暂存缓冲
// 中重组出完整视频帧。它面向实时 USB 回调线程设计：`Feed()` 不分配内存、不加锁，
// 仅通过裸函数指针回调输出，可直接用于 USB 传输回调（项目红线：USB 线程零阻塞）。
//
// Frame boundaries are detected via the FID toggle bit (flips every frame) and
// the EOF bit (last packet of a frame). Erroneous or corrupted frames are
// dropped, never emitted half-way.
// 帧边界通过 FID 翻转位（每帧翻转）与 EOF 位（帧最后一包）检测。错误或残缺帧一律
// 丢弃，绝不输出半帧。
//
// UVC payload header layout (see docs/uvc-protocol-notes.md):
//   Byte 0: bHeaderLength (2..12)
//   Byte 1: bmHeaderInfo — bit0 FID, bit1 EOF, bit2 PTS, bit3 SCR,
//           bit5 RESUMED, bit6 ERR, bit7 EOH
//   Bytes 2..5: dwPresentationTime (100 ns units) when PTS is set
//   Bytes 2..7 or 6..11: SCR (6 bytes) when SCR is set
// UVC 载荷头布局（见 docs/uvc-protocol-notes.md）：
//   字节 0：bHeaderLength（2..12）
//   字节 1：bmHeaderInfo —— 位 0 FID、位 1 EOF、位 2 PTS、位 3 SCR、
//           位 5 RESUMED、位 6 ERR、位 7 EOH
//   字节 2..5：PTS 置位时的 dwPresentationTime（100ns 单位）
//   字节 2..7 或 6..11：SCR 置位时的 SCR（6 字节）

#ifndef UVC_CORE_FRAME_ASSEMBLER_H_
#define UVC_CORE_FRAME_ASSEMBLER_H_

#include <cstddef>
#include <cstdint>

namespace uvc {

// Video frame format handled by the assembler. Determines end-of-frame
// validation. / 拼帧器处理的帧格式，决定帧尾校验方式。
enum class VideoFrameFormat {
  kMjpeg, // Variable-size JPEG frames; validated by SOI/EOI markers. / 变长 JPEG 帧，按 SOI/EOI 标记校验。
  kYuy2,  // Fixed-size YUY2 frames; validated by exact byte length. / 定长 YUY2 帧，按精确字节数校验。
};

// Assembler configuration; `Configure()` allocates the staging buffer, so it
// must run on a control/setup thread, never inside the USB callback.
// 拼帧器配置。`Configure()` 会分配暂存缓冲，必须在控制/初始化线程调用，严禁在
// USB 回调内调用。
struct AssemblerConfig {
  VideoFrameFormat format = VideoFrameFormat::kMjpeg;
  size_t maxFrameBytes = 0;      // Staging buffer capacity in bytes. / 暂存缓冲容量（字节）。
  size_t expectedFrameBytes = 0; // YUY2: width*height*2; MJPEG: 0 (variable). / YUY2 为 width*height*2；MJPEG 固定为 0（变长）。
};

// Result of feeding one USB packet. / 输入单个 USB 包的结果。
enum class FeedResult {
  kNeedMoreData, // Packet consumed; frame still in progress. / 包已消费，帧仍在拼装中。
  kFrameEmitted, // A complete, validated frame was emitted via callback. / 一帧完整且通过校验的帧已经回调输出。
  kFrameDropped, // A frame (partial or complete) was dropped. / 一帧（残缺或完整）被丢弃。
};

class FrameAssembler {
 public:
  // Callback invoked with the completed frame. `pts_100ns` carries the UVC
  // presentation time stamp when available. The buffer is only valid during
  // the callback and belongs to the assembler.
  // 完整帧的回调。`pts_100ns` 为 UVC 呈现时间戳（存在时有效）。缓冲仅在回调期间
  // 有效，所有权属于拼帧器。
  using FrameCallback = void (*)(void* ctx, const uint8_t* frame, size_t size,
                                 uint32_t pts_100ns, bool has_pts);

  FrameAssembler() = default;
  ~FrameAssembler();

  // Non-copyable/non-movable: the staging buffer is fixed once configured.
  // 不可拷贝/移动：暂存缓冲一经配置即固定。
  FrameAssembler(const FrameAssembler&) = delete;
  FrameAssembler& operator=(const FrameAssembler&) = delete;

  // (Re)configures the assembler. Allocates `max_frame_bytes` and resets all
  // state; safe to call again on format changes. Control thread only.
  // （重新）配置拼帧器。分配 `max_frame_bytes` 并复位全部状态；格式切换时可以
  // 重复调用。仅限控制线程。
  void Configure(const AssemblerConfig& config);

  // Returns true when Configure() has been called at least once.
  // 至少调用过一次 Configure() 时返回 true。
  bool IsConfigured() const { return configured_; }

  // Feeds one USB packet (UVC payload header + payload bytes). Returns the
  // feed result; see FeedResult. Never allocates or locks (hot path).
  // 输入一个 USB 包（UVC 载荷头 + 载荷字节）。返回值见 FeedResult。热路径，绝不
  // 分配内存或加锁。
  FeedResult Feed(const uint8_t* packet, size_t packet_size, void* ctx,
                  FrameCallback callback);

  // Clears in-progress state without releasing the staging buffer. Safe when
  // switching formats or recovering from stream stalls.
  // 清空进行中的状态但保留暂存缓冲。适用于格式切换或码流停滞恢复。
  void Reset();

  // Number of frames emitted since construction / last Configure.
  // 自构造 / 上次 Configure 起已输出的帧数。
  uint64_t FramesEmitted() const { return frames_emitted_; }

  // Number of frames dropped (incomplete, ERR bit, overflow, bad markers or
  // wrong fixed length) since construction / last Configure.
  // 自构造 / 上次 Configure 起被丢弃的帧数（残缺、ERR 位、超长、标记错误或定长
  // 不符）。
  uint64_t FramesDropped() const { return frames_dropped_; }

 private:
  bool ValidateFrame() const;
  void DropFrame();

  // Callback-thread state only. / 仅回调（USB）线程访问的状态。
  bool configured_ = false;
  VideoFrameFormat format_ = VideoFrameFormat::kMjpeg;
  size_t expected_frame_bytes_ = 0;
  // Pre-allocated staging buffer. / 预分配暂存缓冲。
  uint8_t* buffer_ = nullptr;
  size_t buffer_capacity_ = 0;

  // Frame accumulation state. / 帧累积状态。
  bool frame_open_ = false;    // A frame is being assembled. / 正在拼装一帧。
  bool have_fid_ = false;      // FID seen at least once. / 至少见过一次 FID。
  uint8_t last_fid_ = 0;       // Last observed FID value. / 最近一次 FID 值。
  bool corrupted_ = false;     // Current frame marked bad. / 当前帧已标记为损坏。
  size_t size_ = 0;            // Bytes accumulated so far. / 已累积字节数。
  uint32_t frame_pts_ = 0;     // PTS captured for current frame. / 当前帧的 PTS。
  bool frame_has_pts_ = false; // PTS valid flag. / PTS 是否有效。

  // Statistics. / 统计计数。
  uint64_t frames_emitted_ = 0;
  uint64_t frames_dropped_ = 0;
};

}  // namespace uvc

#endif  // UVC_CORE_FRAME_ASSEMBLER_H_
