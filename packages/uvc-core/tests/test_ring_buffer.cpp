// Ring buffer unit tests: single-threaded behavior plus multi-threaded SPSC
// stress tests (byte ring integrity under concurrent producer/consumer and
// latest-value exchange monotonicity).
// 环形缓冲单元测试：单线程行为 + 多线程 SPSC 压力测试（字节环并发读写一致性、
// 最新值交换器单调性）。

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

#include "test_util.h"
#include "uvc/ring_buffer.h"

namespace {

// Frame handle exchanged between the USB thread and the renderer thread.
// 在 USB 线程与渲染线程之间交换的帧句柄。
struct FrameHandle {
  uint32_t slot_index = 0;
  uint32_t size = 0;
  uint64_t pts_100ns = 0;
};

}  // namespace

UVC_TEST(ByteRingSingleThread) {
  uvc::SpscByteRing<16> ring;
  uint8_t out[16];

  UVC_EXPECT_EQ(ring.AvailableRead(), 0u);
  UVC_EXPECT_EQ(ring.AvailableWrite(), 16u);

  // Write / read / wrap-around. / 写入、读出与回绕。
  UVC_EXPECT_EQ(ring.Write(reinterpret_cast<const uint8_t*>("abcdefgh"), 8), 8u);
  UVC_EXPECT_EQ(ring.AvailableRead(), 8u);
  UVC_EXPECT_EQ(ring.Read(out, 4), 4u);
  UVC_EXPECT_EQ(std::memcmp(out, "abcd", 4), 0);
  UVC_EXPECT_EQ(ring.Write(reinterpret_cast<const uint8_t*>("0123456789AB"), 12), 12u);
  UVC_EXPECT_EQ(ring.AvailableRead(), 16u);
  UVC_EXPECT_EQ(ring.Read(out, 16), 16u);
  UVC_EXPECT_EQ(std::memcmp(out, "efgh0123456789AB", 16), 0);

  // Full ring: partial write and overflow accounting. / 满环：部分写入与溢出统计。
  UVC_EXPECT_EQ(ring.Write(reinterpret_cast<const uint8_t*>("XXXXXXXXXXXXXXXX"), 16), 16u);
  UVC_EXPECT_EQ(ring.Write(reinterpret_cast<const uint8_t*>("YY"), 2), 0u);
  UVC_EXPECT_EQ(ring.OverflowedBytes(), 2u);
  UVC_EXPECT_EQ(ring.Read(out, 16), 16u);
  UVC_EXPECT_EQ(std::memcmp(out, "XXXXXXXXXXXXXXXX", 16), 0);

  // Partial read smaller than available. / 部分读出。
  UVC_EXPECT_EQ(ring.Write(reinterpret_cast<const uint8_t*>("zz"), 2), 2u);
  UVC_EXPECT_EQ(ring.Read(out, 1), 1u);
  UVC_EXPECT_EQ(out[0], 'z');
  UVC_EXPECT_EQ(ring.Read(out, 16), 1u);
  UVC_EXPECT_EQ(out[0], 'z');
  UVC_EXPECT_EQ(ring.AvailableRead(), 0u);
}

UVC_TEST(ByteRingReset) {
  uvc::SpscByteRing<8> ring;
  UVC_EXPECT_EQ(ring.Write(reinterpret_cast<const uint8_t*>("abcd"), 4), 4u);
  ring.Reset();
  UVC_EXPECT_EQ(ring.AvailableRead(), 0u);
  UVC_EXPECT_EQ(ring.AvailableWrite(), 8u);
  UVC_EXPECT_EQ(ring.OverflowedBytes(), 0u);
}

UVC_TEST(ExchangeLatestValueSemantics) {
  uvc::SpscExchange<int> exchange;
  int value = -1;

  // Nothing published yet. / 尚未发布。
  UVC_EXPECT_FALSE(exchange.TryGetLatest(&value));

  exchange.Publish(7);
  UVC_EXPECT_TRUE(exchange.TryGetLatest(&value));
  UVC_EXPECT_EQ(value, 7);
  // No new publish: second read reports nothing new.
  // 无新发布：第二次读取无新值。
  UVC_EXPECT_FALSE(exchange.TryGetLatest(&value));

  // Two rapid publishes: only the latest survives (zero frame buildup rule).
  // 连续两次发布：仅最新值可见（零帧堆积规则）。
  exchange.Publish(8);
  exchange.Publish(9);
  UVC_EXPECT_TRUE(exchange.TryGetLatest(&value));
  UVC_EXPECT_EQ(value, 9);
  UVC_EXPECT_FALSE(exchange.TryGetLatest(&value));
  UVC_EXPECT_EQ(exchange.PublishedCount(), 3u);
}

UVC_TEST(ExchangeFrameHandles) {
  uvc::SpscExchange<FrameHandle> exchange;
  FrameHandle frame{};
  frame.slot_index = 3;
  frame.size = 1920u * 1080u * 2u;
  frame.pts_100ns = 987654321u;
  exchange.Publish(frame);

  FrameHandle got{};
  UVC_EXPECT_TRUE(exchange.TryGetLatest(&got));
  UVC_EXPECT_EQ(got.slot_index, 3u);
  UVC_EXPECT_EQ(got.size, 1920u * 1080u * 2u);
  UVC_EXPECT_EQ(got.pts_100ns, 987654321u);
}

UVC_TEST(ByteRingConcurrentStress) {
  // 1 MiB deterministic pattern through a 4 KiB ring from two threads.
  // 两条线程将 1MiB 确定性图案写入 4KiB 环形缓冲并读出比对。
  constexpr size_t kTotal = 1u << 20;
  auto ring = std::make_unique<uvc::SpscByteRing<4096>>();
  std::vector<uint8_t> produced(kTotal);
  std::vector<uint8_t> consumed(kTotal);
  for (size_t i = 0; i < kTotal; ++i) {
    produced[i] = static_cast<uint8_t>(i * 7u + 3u);
  }

  std::thread producer([&ring, &produced] {
    size_t done = 0;
    uint32_t seed = 12345;
    while (done < kTotal) {
      seed = seed * 1664525u + 1013904223u;
      size_t chunk = 1 + (seed >> 24) % 64;
      chunk = std::min(chunk, kTotal - done);
      const size_t written = ring->Write(produced.data() + done, chunk);
      done += written;
    }
  });
  std::thread consumer([&ring, &consumed] {
    size_t done = 0;
    uint32_t seed = 98765;
    while (done < kTotal) {
      seed = seed * 1664525u + 1013904223u;
      size_t chunk = 1 + (seed >> 24) % 64;
      chunk = std::min(chunk, kTotal - done);
      const size_t read = ring->Read(consumed.data() + done, chunk);
      done += read;
    }
  });

  producer.join();
  consumer.join();
  UVC_EXPECT_EQ(std::memcmp(produced.data(), consumed.data(), kTotal), 0);
}

UVC_TEST(ExchangeConcurrentMonotonic) {
  // The consumer must observe monotonically non-decreasing values ending at
  // the final publish; the published count must match exactly.
  // 消费者观察到的值必须单调不减且以最后一次发布收尾；发布计数必须精确匹配。
  uvc::SpscExchange<uint32_t> exchange;
  constexpr uint32_t kLast = 200000;

  std::thread producer([&exchange] {
    for (uint32_t i = 1; i <= kLast; ++i) {
      exchange.Publish(i);
    }
  });

  uint32_t latest = 0;
  bool monotonic = true;
  while (latest < kLast) {
    uint32_t value = 0;
    if (exchange.TryGetLatest(&value)) {
      if (value < latest) {
        monotonic = false; // Went backwards: impossible without a race. / 倒退：无竞争时不可能发生。
      }
      latest = value;
    }
  }
  producer.join();

  UVC_EXPECT_TRUE(monotonic);
  UVC_EXPECT_EQ(latest, kLast);
  UVC_EXPECT_EQ(exchange.PublishedCount(), static_cast<uint64_t>(kLast));
}
