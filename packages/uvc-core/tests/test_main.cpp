// Test runner entry: executes all registered tests and reports results.
// 测试入口：执行全部注册测试并输出结果。

#include "test_util.h"

int main() {
  const size_t total = ::uvc_test::Registry().size();
  for (const auto& entry : ::uvc_test::Registry()) {
    std::printf("[ RUN  ] %s\n", entry.name);
    entry.fn();
  }
  std::printf("%zu tests run, %d failed\n", total, ::uvc_test::Failures());
  return ::uvc_test::Failures() == 0 ? 0 : 1;
}
