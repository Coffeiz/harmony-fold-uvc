# 开发入口

[English](README.en.md)

## 联合开发与主线同步

以下命令适用于 Coffeiz 的 Fork。上游合并后、开始下一项工作前，确认工作区干净并核对远端。按顺序执行，任何一步失败都先停止。若 main 分叉，检查独有提交，禁止强制覆盖。

```sh
git status -sb
git remote -v
git fetch upstream main
gh repo sync Coffeiz/harmony-fold-uvc --source Natsuho-1947/harmony-fold-uvc --branch main
git fetch origin main
git switch main
git merge --ff-only origin/main
git rev-parse upstream/main origin/main main
```

确认三个 SHA 一致，再从 `upstream/main` 创建功能分支。仅将功能分支推送到 `origin`，以 `Coffeiz:<分支>` 为来源、`Natsuho-1947/harmony-fold-uvc:main` 为目标发起 PR。Fork CI 用于预检，正式验收和发布以上游为准。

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
