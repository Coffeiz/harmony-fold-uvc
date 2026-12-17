# 单仓架构

[English](README.en.md)

## 当前模块目录树

```text
packages/
├── uvc-core/
│   ├── Cargo.toml
│   ├── rust/lib.rs
│   ├── CMakeLists.txt
│   ├── include/uvc/
│   ├── src/
│   └── tests/
├── engine/
│   ├── Cargo.toml
│   └── src/lib.rs
├── harmony-ffi/
│   ├── Cargo.toml
│   ├── src/lib.rs
│   ├── include/fold_uvc.h
│   └── tests/abi_smoke.cpp
└── gl-shaders/
    ├── CMakeLists.txt
    └── shaders/
```

按职责组织模块。根 Cargo.toml 只登记三个 Rust 包，CMake 仍管理 C++ 与 GLSL。目前仅验证了 YUY2 帧槽大小计算，尚未接入设备。历史实现的去向见[迁移说明](../../legacy/README.md)。

| 路径 | 职责 | 状态 |
| --- | --- | --- |
| `apps/uvc-probe-cli` | 主机诊断 | main |
| `packages/uvc-core` | 纯 C++17 对照实现 | main |
| `packages/gl-shaders` | 共享着色器 | main |
| `apps/fold-uvc-monitor/entry/src/main/ets` | 界面、授权、设备发现 | 应用分支 |
| `apps/fold-uvc-monitor/entry/src/main/cpp` | 桥接、传输与音视频适配 | 应用分支 |
| `Cargo.toml`, `packages/uvc-core/rust` | 工作区与可移植协议 | 主机骨架 |
| `packages/engine` | 会话、帧所有权、音频环形缓冲 | 主机骨架 |
| `packages/harmony-ffi` | 宿主接口 | 主机骨架 |

## 目标依赖方向

ArkTS → Node-API → C ABI → engine → uvc-core。引擎接收平台事件并输出命令。鸿蒙头文件、驱动调用及渲染留在宿主。CLI 通过可移植核心复用协议规则。

区分控制和媒体数据。现有 ArkTS USB 推送会传递载荷，调整前先测复制成本。目标原生渲染只取最新完整帧，上传后归还使用权。禁止复用仍有读者的槽位。

新增依赖、缓冲所有权、线程切换及停止顺序在此维护。长期取舍写入 [ADR](../adr/README.md)。
