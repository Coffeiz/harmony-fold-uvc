// Lock-free 4-slot frame buffer pool paired with uvc::SpscExchange.
// 配合 uvc::SpscExchange 使用的无锁 4 槽位帧缓冲池。
//
// Why 4 slots?
//   At any instant on the SPSC boundary, up to 3 slots may be referenced:
//     1) `consumer_slot_`      — currently being uploaded to GPU by the renderer,
//     2) `published_slot_`     — latest published slot in SpscExchange,
//     3) `prev_published_slot_`— previously published slot (guards the brief
//        window between TryGetLatest() reading a handle and storing consumer_slot_).
//   With 4 slots total, the producer ALWAYS finds at least 1 free slot with zero
//   mutexes, zero heap allocations, and zero tearing.
// 为什么需要 4 个槽位？
//   在 SPSC 边界的任意时刻，最多有 3 个槽位被引用：
//     1) `consumer_slot_`      —— 渲染线程正在上传到 GPU 的槽位，
//     2) `published_slot_`     —— SpscExchange 中最新发布的槽位，
//     3) `prev_published_slot_`—— 上一次发布的槽位（保护 TryGetLatest() 读取句柄
//        到写入 consumer_slot_ 之间的极短窗口）。
//   共有 4 个槽位时，生产者永远能无锁、零分配、零撕裂地拿到至少 1 个空闲槽位。

#ifndef FOLD_UVC_MONITOR_FRAME_SLOT_POOL_H_
#define FOLD_UVC_MONITOR_FRAME_SLOT_POOL_H_

#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "uvc/descriptor_types.h"
#include "uvc/ring_buffer.h"

namespace monitor {

// Small trivially-copyable handle exchanged via uvc::SpscExchange.
// 通过 uvc::SpscExchange 传递的小型可平凡拷贝帧句柄。
struct FrameHandle {
  uint32_t slotIndex = 0;
  uint32_t size = 0;
  uint16_t width = 0;
  uint16_t height = 0;
  uvc::VideoFormatKind format = uvc::VideoFormatKind::kUncompressed;
  uint64_t sequence = 0;
  int64_t captureTimeNs = 0;
};

class FrameSlotPool {
 public:
  static constexpr uint32_t kNumSlots = 4;
  static constexpr uint32_t kInvalidSlot = 0xFFFFFFFFu;

  // Allocates `slot_capacity` bytes per slot (control thread only).
  // 为每个槽位预分配 `slot_capacity` 字节（仅限控制线程）。
  void Allocate(size_t slot_capacity) {
    slot_capacity_ = slot_capacity;
    for (uint32_t i = 0; i < kNumSlots; ++i) {
      slots_[i].assign(slot_capacity, 0);
    }
    consumer_slot_.store(kInvalidSlot, std::memory_order_relaxed);
    published_slot_ = kInvalidSlot;
    prev_published_slot_ = kInvalidSlot;
    sequence_ = 0;
    exchange_ = std::make_unique<uvc::SpscExchange<FrameHandle>>();
  }

  size_t SlotCapacity() const { return slot_capacity_; }

  // Producer thread: copies a completed frame into a guaranteed-free slot and
  // publishes it to the renderer, overwriting any unread older frame.
  // 生产者线程：将完整帧拷贝到保证空闲的槽位并发布给渲染器，自动覆盖未读旧帧。
  bool PublishCopy(const uint8_t* data, size_t size, uint16_t width, uint16_t height,
                   uvc::VideoFormatKind format, int64_t capture_time_ns) {
    if (data == nullptr || size == 0 || size > slot_capacity_ || !exchange_) {
      return false;
    }
    const uint32_t slot = AcquireWritableSlot();
    std::memcpy(slots_[slot].data(), data, size);

    FrameHandle h;
    h.slotIndex = slot;
    h.size = static_cast<uint32_t>(size);
    h.width = width;
    h.height = height;
    h.format = format;
    h.sequence = ++sequence_;
    h.captureTimeNs = capture_time_ns;

    prev_published_slot_ = published_slot_;
    published_slot_ = slot;
    exchange_->Publish(h);
    return true;
  }

  // Consumer thread: acquires the latest published slot and locks it from
  // producer reuse until ReleaseLatest() is called.
  // 消费者线程：获取最新发布槽位并锁定防止生产者复用，直到调用 ReleaseLatest()。
  bool TryAcquireLatest(FrameHandle* out_handle, const uint8_t** out_data) {
    if (!exchange_) {
      return false;
    }
    for (int attempt = 0; attempt < 3; ++attempt) {
      FrameHandle h;
      if (!exchange_->TryGetLatest(&h)) {
        return false;
      }
      if (h.slotIndex >= kNumSlots || h.size > slot_capacity_) {
        return false;
      }
      consumer_slot_.store(h.slotIndex, std::memory_order_seq_cst);
      // Guard against the producer completing >= 2 full frames in the narrow
      // window between TryGetLatest() and consumer_slot_.store().
      // 防止在 TryGetLatest() 与 consumer_slot_.store() 极短窗口内生产者又完成 >= 2 帧。
      const uint64_t latest_seq = exchange_->PublishedCount();
      if (latest_seq >= h.sequence && (latest_seq - h.sequence) < 2u) {
        *out_handle = h;
        *out_data = slots_[h.slotIndex].data();
        return true;
      }
    }
    consumer_slot_.store(kInvalidSlot, std::memory_order_release);
    return false;
  }

  // Consumer thread: releases the currently held slot after GPU upload.
  // 消费者线程：在 GPU 上传完成后释放当前持有的槽位。
  void ReleaseLatest() {
    consumer_slot_.store(kInvalidSlot, std::memory_order_release);
  }

  uint64_t PublishedCount() const {
    return exchange_ ? exchange_->PublishedCount() : 0;
  }

 private:
  uint32_t AcquireWritableSlot() const {
    const uint32_t consumer = consumer_slot_.load(std::memory_order_seq_cst);
    for (uint32_t i = 0; i < kNumSlots; ++i) {
      if (i != consumer && i != published_slot_ && i != prev_published_slot_) {
        return i;
      }
    }
    return 0;
  }

  size_t slot_capacity_ = 0;
  std::vector<uint8_t> slots_[kNumSlots];
  alignas(uvc::kCacheLineSize) std::atomic<uint32_t> consumer_slot_{kInvalidSlot};
  uint32_t published_slot_ = kInvalidSlot;      // Producer-private. / 生产者私有。
  uint32_t prev_published_slot_ = kInvalidSlot; // Producer-private. / 生产者私有。
  uint64_t sequence_ = 0;                       // Producer-private. / 生产者私有。
  std::unique_ptr<uvc::SpscExchange<FrameHandle>> exchange_;
};

}  // namespace monitor

#endif  // FOLD_UVC_MONITOR_FRAME_SLOT_POOL_H_
