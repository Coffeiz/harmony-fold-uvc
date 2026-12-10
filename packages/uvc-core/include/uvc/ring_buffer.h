// Lock-free single-producer single-consumer primitives. / 无锁单生产者单消费者原语。
//
// Two complementary components for the zero-frame-buildup pipeline
// (project red line: < 40 ms end-to-end, no unbounded queues):
//   * SpscExchange<T>  — double-buffered "latest value" exchange for video
//     frame handles: the producer overwrites, the consumer always reads the
//     newest completed frame; older frames are implicitly dropped.
//   * SpscByteRing<N>  — fixed-capacity byte ring for PCM audio streaming
//     with partial writes/reads and overflow accounting.
// 面向"零帧堆积"管线的两个互补组件（项目红线：端到端 < 40ms、禁止无界队列）：
//   * SpscExchange<T>  —— 双缓冲"最新值"交换器，用于视频帧句柄：生产者覆盖写，
//     消费者总是读到最新完整帧，旧帧被隐式丢弃。
//   * SpscByteRing<N>  —— 定容字节环形缓冲，用于 PCM 音频流，支持部分读写与
//     溢出统计。
//
// Both are header-only, C++17, allocation-free after construction, and use
// only std::atomics — no mutexes, no OS headers (uvc-core purity rule).
// 两者均为仅头文件、C++17、构造后零分配，且只使用 std::atomic —— 无互斥锁、无
// 系统头文件（uvc-core 纯净性红线）。
//
// Thread contract: exactly one producer thread and one consumer thread.
// Violating the SPSC contract is a data race.
// 线程契约：严格一个生产者线程与一个消费者线程。违反 SPSC 契则构成数据竞争。

#ifndef UVC_CORE_RING_BUFFER_H_
#define UVC_CORE_RING_BUFFER_H_

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace uvc {

// Prevent false sharing between producer and consumer indices.
// 避免生产者与消费者索引之间的伪共享。
constexpr size_t kCacheLineSize = 64;

// ---------------------------------------------------------------------------
// SpscByteRing: fixed-capacity lock-free SPSC byte ring. / 定容无锁 SPSC 字节环。
// ---------------------------------------------------------------------------
//
// Monotonic 64-bit head/tail counters (never wrapped manually; the index is
// masked on access), so full and empty are unambiguous and no slot is wasted.
// At a sustained 500 MB/s the 2^64 counter space lasts over a thousand years.
// 使用单调递增的 64 位 head/tail 计数（访问时按掩码取下标），因此"满"与"空"无歧
// 义且不浪费槽位。以持续 500MB/s 计算，2^64 计数空间可支撑千年以上。
template <size_t Capacity>
class SpscByteRing {
  static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two / Capacity 必须是 2 的幂");
  static_assert(Capacity > 0, "Capacity must be positive / Capacity 必须为正");

 public:
  // Producer thread: writes at most `size` bytes, returns the number of bytes
  // actually written (short when the ring is full). Bytes beyond the returned
  // count are counted as overflowed.
  // 生产者线程：最多写入 `size` 字节，返回实际写入字节数（环形缓冲满时不足额）。
  // 未写入的字节计入溢出统计。
  size_t Write(const uint8_t* data, size_t size) {
    const size_t head = head_.load(std::memory_order_relaxed);
    const size_t tail = tail_.load(std::memory_order_acquire);
    // Clamp to the ring capacity: under the SPSC contract `head - tail` never
    // exceeds Capacity, but keeping the bound explicit guarantees that every
    // memcpy below is provably capacity-bounded (helps fortified builds) and
    // degrades safely instead of wrapping if the contract is ever violated.
    // 将占用量限制在环容量内：SPSC 契约下 `head - tail` 不会超过 Capacity，
    // 显式保留该界可确保下方每个 memcpy 的长度可证明地以容量为上界（有利于
    // fortify 构建），且契约被破坏时安全退化而非计数回绕。
    const size_t used_raw = head - tail;
    const size_t used = used_raw > Capacity ? Capacity : used_raw;
    const size_t free_space = Capacity - used;
    const size_t to_write = size < free_space ? size : free_space;
    if (size > to_write) {
      overflow_bytes_.fetch_add(size - to_write, std::memory_order_relaxed);
    }
    if (to_write > 0) {
      // Split at the physical end of the storage with explicit branches: on
      // each branch every memcpy length is provably bounded by the branch
      // condition, so no `a - b` correlation has to be proven by the
      // compiler (keeps fortified builds warning-free).
      // 以存储区物理末端为界显式分支拆分：每条分支上的 memcpy 长度都可由
      // 分支条件直接定界，编译器无需证明 `a - b` 的相关性（fortify 构建无告警）。
      const size_t pos = head & kMask;
      const size_t contiguous = Capacity - pos;
      if (to_write <= contiguous) {
        std::memcpy(buf_.data() + pos, data, to_write);
      } else {
        std::memcpy(buf_.data() + pos, data, contiguous);
        std::memcpy(buf_.data(), data + contiguous, to_write - contiguous);
      }
      head_.store(head + to_write, std::memory_order_release);
    }
    return to_write;
  }

  // Consumer thread: reads at most `size` bytes, returns the number of bytes
  // actually read (short when the ring is empty).
  // 消费者线程：最多读取 `size` 字节，返回实际读取字节数（环形缓冲空时为 0）。
  size_t Read(uint8_t* out, size_t size) {
    const size_t tail = tail_.load(std::memory_order_relaxed);
    const size_t head = head_.load(std::memory_order_acquire);
    // Same capacity clamp as in Write(): keeps memcpy lengths provably
    // bounded even if the SPSC contract is ever violated.
    // 与 Write() 相同的容量钳制：即使 SPSC 契约被破坏，也保证 memcpy 长度
    // 可证明有界。
    const size_t used_raw = head - tail;
    const size_t used = used_raw > Capacity ? Capacity : used_raw;
    const size_t to_read = size < used ? size : used;
    if (to_read > 0) {
      // Same explicit-branch split as in Write(). / 与 Write() 相同的显式分支拆分。
      const size_t pos = tail & kMask;
      const size_t contiguous = Capacity - pos;
      if (to_read <= contiguous) {
        std::memcpy(out, buf_.data() + pos, to_read);
      } else {
        std::memcpy(out, buf_.data() + pos, contiguous);
        std::memcpy(out + contiguous, buf_.data(), to_read - contiguous);
      }
      tail_.store(tail + to_read, std::memory_order_release);
    }
    return to_read;
  }

  // Bytes currently readable. Approximate when called concurrently.
  // 当前可读字节数。并发调用时为近似值。
  size_t AvailableRead() const {
    return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
  }

  // Bytes currently writable. Approximate when called concurrently.
  // 当前可写字节数。并发调用时为近似值。
  size_t AvailableWrite() const { return Capacity - AvailableRead(); }

  // Total bytes dropped due to a full ring (approximate from consumer side).
  // 因环形缓冲满而丢弃的总字节数（消费侧读取为近似值）。
  uint64_t OverflowedBytes() const {
    return overflow_bytes_.load(std::memory_order_relaxed);
  }

  // Clears content and counters. Only allowed when both threads are stopped.
  // 清空内容与计数。仅允许在两条线程均停止后调用。
  void Reset() {
    head_.store(0, std::memory_order_relaxed);
    tail_.store(0, std::memory_order_relaxed);
    overflow_bytes_.store(0, std::memory_order_relaxed);
  }

 private:
  static constexpr size_t kMask = Capacity - 1;

  alignas(kCacheLineSize) std::atomic<size_t> head_{0}; // Producer cursor. / 生产者游标。
  alignas(kCacheLineSize) std::atomic<size_t> tail_{0}; // Consumer cursor. / 消费者游标。
  alignas(kCacheLineSize) std::atomic<uint64_t> overflow_bytes_{0}; // Dropped bytes. / 溢出字节计数。
  std::array<uint8_t, Capacity> buf_{}; // Storage. / 存储。
};

// ---------------------------------------------------------------------------
// SpscExchange: double-buffered latest-value exchange with seqlock reads.
// SpscExchange：双缓冲"最新值"交换器（seqlock 读取）。
// ---------------------------------------------------------------------------
//
// The producer publishes into the inactive slot and flips an atomic active
// index; the consumer copies the active slot with a seqlock-style validate
// loop. Two rapid publishes simply overwrite the pending slot: the consumer
// always observes the most recent value, which implements the project rule
// "render only the latest complete frame; drop older frames" without any
// queueing.
// 生产者向非活动槽位写入并翻转原子活动索引；消费者以 seqlock 校验循环复制活动
// 槽位。连续两次发布会直接覆盖待发布槽位：消费者永远读到最新值，从而在无队列的
// 前提下实现项目规则"只渲染最新完整帧，丢弃旧帧"。
//
// T must be trivially copyable and small (a handle/index struct), because
// copies happen on both sides. The frame payload itself must live in a
// separate pre-allocated pool referenced by T.
// T 必须可平凡拷贝且较小（句柄/索引结构体），因为两侧都会发生拷贝。帧数据本身
// 应存放在 T 所引用的独立预分配内存池中。
template <typename T>
class SpscExchange {
  static_assert(std::is_trivially_copyable<T>::value,
                "T must be trivially copyable / T 必须可平凡拷贝");

 public:
  // Producer thread: publishes `value` as the new latest value, overwriting
  // any previously published-but-unconsumed value.
  // 生产者线程：将 `value` 发布为最新值，覆盖任何已发布但未被消费的旧值。
  void Publish(const T& value) {
    const uint32_t slot_index = 1u - active_.load(std::memory_order_relaxed);
    Slot& slot = slots_[slot_index];
    // Begin write: mark sequence odd so concurrent readers retry.
    // 开始写入：将序列号置为奇数，使并发读者重试。
    slot.seq.store(slot.seq.load(std::memory_order_relaxed) + 1u, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    slot.value = value;
    std::atomic_thread_fence(std::memory_order_release);
    // End write: even sequence, then flip the active index.
    // 结束写入：序列号回到偶数，然后翻转活动索引。
    slot.seq.store(slot.seq.load(std::memory_order_relaxed) + 1u, std::memory_order_release);
    active_.store(slot_index, std::memory_order_release);
    published_count_.fetch_add(1, std::memory_order_acq_rel);
  }

  // Consumer thread: copies the latest published value into `out`. Returns
  // false when nothing new was published since the last successful call, or
  // when the writer is racing too hard (caller retries).
  // 消费者线程：把最新发布值拷贝到 `out`。自上次成功调用后无新值、或写者竞争过于
  // 激烈时返回 false（由调用者重试）。
  bool TryGetLatest(T* out) {
    uint64_t count = published_count_.load(std::memory_order_acquire);
    for (int attempt = 0; attempt < 4; ++attempt) {
      if (count == last_seen_count_) {
        return false; // Nothing new since the last read. / 自上次读取后无新值。
      }
      const uint32_t slot_index = active_.load(std::memory_order_acquire);
      const uint32_t seq_before = slots_[slot_index].seq.load(std::memory_order_acquire);
      if ((seq_before & 1u) != 0) {
        continue; // Writer in progress on this slot. / 该槽位正在写入。
      }
      *out = slots_[slot_index].value;
      std::atomic_thread_fence(std::memory_order_acquire);
      const uint32_t seq_after = slots_[slot_index].seq.load(std::memory_order_relaxed);
      const uint64_t count_after = published_count_.load(std::memory_order_acquire);
      if (seq_before == seq_after) {
        if (count_after == count) {
          last_seen_count_ = count;
          return true;
        }
        // A newer publish happened while copying; retry against the newer
        // count to guarantee latest-value semantics.
        // 拷贝期间发生了更新发布；按更新的计数重试，保证"最新值"语义。
        count = count_after;
      }
    }
    return false; // Busy; caller should call again. / 竞争繁忙，调用方应重试。
  }

  // Total publishes so far. Approximate when called concurrently.
  // 到目前为止的发布总次数。并发调用时为近似值。
  uint64_t PublishedCount() const {
    return published_count_.load(std::memory_order_acquire);
  }

 private:
  struct Slot {
    std::atomic<uint32_t> seq{0}; // Even = stable, odd = write in progress. / 偶数 = 稳定，奇数 = 写入中。
    T value{};
  };

  static_assert(sizeof(Slot) <= 8 * kCacheLineSize,
                "T is too large for the exchange; keep it a small handle struct / T 过大；请保持为小型句柄结构体");

  Slot slots_[2]{};
  alignas(kCacheLineSize) std::atomic<uint32_t> active_{0};   // Published slot index. / 已发布槽位索引。
  alignas(kCacheLineSize) std::atomic<uint64_t> published_count_{0}; // Publish counter. / 发布计数。
  uint64_t last_seen_count_ = 0; // Consumer-private. / 消费者线程私有。
};

}  // namespace uvc

#endif  // UVC_CORE_RING_BUFFER_H_
