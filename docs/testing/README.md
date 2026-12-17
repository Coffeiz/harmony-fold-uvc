# 验证指南

[English](README.en.md)

## 主机基线

在仓库根目录使用 CMake 和 C++17 编译器运行。命令与 [CI](../../.github/workflows/ci.yml) 对齐。

```sh
cmake -S packages/uvc-core -B build/uvc-core -DCMAKE_BUILD_TYPE=Release -DUVC_CORE_BUILD_TESTS=ON
cmake --build build/uvc-core --parallel
ctest --test-dir build/uvc-core --output-on-failure
cmake -S packages/gl-shaders -B build/gl-shaders -DCMAKE_BUILD_TYPE=Release -DGL_SHADERS_BUILD_TESTS=ON
cmake --build build/gl-shaders --parallel
ctest --test-dir build/gl-shaders --output-on-failure
```

支持 Clang 消毒器的主机可单独运行以下检查。区分测试程序报告的用例数和 CTest 目标数。

```sh
mkdir -p build
clang++ -std=c++17 -O2 -pthread -fsanitize=address,undefined -Ipackages/uvc-core/include packages/uvc-core/src/*.cpp packages/uvc-core/tests/*.cpp -o build/uvc-sanitized
UBSAN_OPTIONS=halt_on_error=1 build/uvc-sanitized
```

## P1 差异测试

[P0](p0.md) 后固定 C++ 和 Rust 的 SHA。选定参照前记录 main 与应用快照的解析器差异。覆盖基线全部 22 例，共用合成畸形描述符、截断载荷、跨块边界及固定种子的模糊语料。

相同有序事件下，解析字段、错误、帧内容、边界及丢帧决策须 100% 一致。比较语义字段，排除填充和地址。队列使用确定性调度回放，并以独立并发压力测试检查单调性和所有权。

差异未消除前暂停替换，将最小复现输入附到[报告](../reports/README.md)。参照实现缺陷单独审核修复，再重跑两端。
