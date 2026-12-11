// Minimal registration-based test harness, no external framework.
// 极简注册式测试框架，不依赖外部测试库。

#ifndef UVC_CORE_TESTS_TEST_UTIL_H_
#define UVC_CORE_TESTS_TEST_UTIL_H_

#include <cstdio>
#include <string>
#include <type_traits>
#include <vector>

namespace uvc_test {

// A test is a plain function registered into a global list before main().
// 测试是注册进全局列表的普通函数，于 main() 前完成注册。
using TestFn = void (*)();

struct TestEntry {
  const char* name;
  TestFn fn;
};

inline std::vector<TestEntry>& Registry() {
  static std::vector<TestEntry> registry;
  return registry;
}

inline int& Failures() {
  static int failures = 0;
  return failures;
}

inline void ReportFailure(const char* file, int line, const std::string& what) {
  ++Failures();
  std::printf("    FAIL %s:%d: %s\n", file, line, what.c_str());
}

// Stringifies arithmetic values and strings for failure messages.
// 为失败信息把算术值与字符串统一转成文本。
template <typename T>
inline std::string Stringify(const T& value) {
  if constexpr (std::is_same_v<std::decay_t<T>, std::string>) {
    return "\"" + value + "\"";
  } else if constexpr (std::is_arithmetic_v<T>) {
    return std::to_string(value);
  } else if constexpr (std::is_enum_v<T>) {
    return std::to_string(static_cast<long long>(value));
  } else {
    return "<value>";
  }
}

template <typename A, typename B>
inline void ExpectEqImpl(const char* file, int line, const char* expr, const A& actual,
                         const B& expected) {
  if (!(actual == expected)) {
    ReportFailure(file, line,
                  std::string(expr) + " (actual=" + Stringify(actual) +
                      ", expected=" + Stringify(expected) + ")");
  }
}

}  // namespace uvc_test

// Registers the function and appends the pair (name, fn) to the registry.
// 注册测试函数并把 (name, fn) 追加到注册表。
#define UVC_TEST(name)                                                        \
  static void name();                                                         \
  [[maybe_unused]] static const bool name##_registered_ = [] {                \
    ::uvc_test::Registry().push_back({#name, &name});                         \
    return true;                                                              \
  }();                                                                        \
  static void name()

#define UVC_EXPECT_TRUE(expr)                                                 \
  do {                                                                        \
    if (!(expr)) {                                                            \
      ::uvc_test::ReportFailure(__FILE__, __LINE__, #expr);                   \
    }                                                                         \
  } while (0)

#define UVC_EXPECT_FALSE(expr) UVC_EXPECT_TRUE(!(expr))

#define UVC_EXPECT_EQ(actual, expected)                                       \
  do {                                                                        \
    ::uvc_test::ExpectEqImpl(__FILE__, __LINE__, #actual " == " #expected,    \
                             (actual), (expected));                           \
  } while (0)

#endif  // UVC_CORE_TESTS_TEST_UTIL_H_
