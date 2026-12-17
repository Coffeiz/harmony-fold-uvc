# 开发入口

[English](README.en.md)

## Rust 主机骨架

在仓库根目录使用 Rust 1.85+、rustfmt、Clippy 和 C++17 编译器。以下静态库链接示例适用于 macOS。

```sh
cargo fmt --all --check
cargo clippy --workspace --all-targets --locked -- -D warnings
cargo test --workspace --locked
cargo build --workspace --locked
clang++ -std=c++17 -Ipackages/harmony-ffi/include packages/harmony-ffi/tests/abi_smoke.cpp target/debug/libharmony_ffi.a -o target/abi-smoke
target/abi-smoke
```

退出码 0 代表 C++ 调用经 harmony-ffi、engine 到达 uvc-core，1920×1080 的紧密 YUY2 帧返回 4,147,200 字节，奇数宽度返回 0。此检查不覆盖鸿蒙交叉编译、设备授权和显示。

## 应用分支

选择基线前执行 `git status -sb` 和 `git branch -avv`。可移植模块从 main 开始。应用实验可先在当前检出中查看已核对的应用快照。

```sh
git show 2c0c77a:apps/fold-uvc-monitor/README.md
git diff main 2c0c77a -- packages/uvc-core
```

真机工作使用独立主题分支，记录应用 SHA 和从 main 带入的治理变更。在包含应用的检出中用 DevEco Studio 打开 `apps/fold-uvc-monitor`。SDK 路径和签名材料留在本机。

主机诊断见 [CLI 指南](../../apps/uvc-probe-cli/README.md)，CI 等价命令见[测试指南](../testing/README.md)。构建流程复现后再收录到这里。
