# 验证指南

[English](README.en.md)

## Fold UVC CI

推送 main 或向 main 提交 PR 时运行 **full**。其他分支推送运行 **quick**，对比与 origin/main 的共同祖先。工作流进入默认分支后可手动选择 mode 和 base。合并前核对测试 SHA，主机验收以“完整验收”为准。

| 任务 | 覆盖范围 |
| --- | --- |
| quality | 始终验证任务选择、汇总逻辑、Git 索引中的文档配对和本地链接、技能元数据及入口。 |
| rust | Cargo 工作区格式、Clippy 零警告、按锁文件构建及测试。 |
| abi | Rust 或 ABI 变更后将 C++ 调用方链接到 Rust 静态库并运行。 |
| native | CMake 构建与 C++ 单测、着色器自检、CLI 自检及至少 22 项 ASan/UBSan 基线测试。 |

快速检查覆盖重命名前后路径。空差异、未知路径或基线解析失败时执行全部任务。汇总要求计划内任务成功、计划外任务跳过。CI 不涉及签名和设备访问，[真机验收](p0.md)单独执行。

在仓库根目录使用 Node 24、CMake 3.20+、Clang 和 [Rust 开发工具](../development/README.md) 运行以下命令。新文档先暂存，再检查 Git 索引。

```sh
node scripts/ci/quality.ts
bash scripts/ci/native.sh
```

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
