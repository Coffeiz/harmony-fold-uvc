# harmony-fold-uvc

[English](README.en.md)

> **联合开发已重启 · P0 验证中**
>
> 项目于 2026-12-12 暂停维护，现由 Natsuho-1947 与 Coffeiz 在原有 C++ 实现上继续开发。Rust 主机骨架已通过本地测试，鸿蒙采集与工具链仍待[真机验收](docs/testing/p0.md)。重启版本尚未正式发布。

鸿蒙 7（HarmonyOS NEXT / 7）原生超低延迟 USB UVC 采集卡显示器（Fold S 随身 OLED 便携屏）Monorepo。

## 协作分工

- **架构与审核（Antigravity / 氖猫）**
  - 把控整体架构方向、延迟预算（`< 40ms`）与模块接口契约。
  - 审核 `main` 分支与所有 Pull Request（PR）。
- **工程实现（DevEco Code - GLM / GPT）**
  - `packages/uvc-core`：C++17 UVC/UAC 描述符解析、Iso/Bulk 拼帧与无锁环形缓冲。
  - `packages/gl-shaders`：OpenGL ES 3.0 后处理着色器（YUY2 转 RGBA、伪 HDR、CRT 扫描线）。
  - `apps/fold-uvc-monitor`：鸿蒙 7 主应用（ArkTS UI、`@ohos.usbManager` 授权、`XComponent` + NAPI/NDK 管线、EGL 渲染与 `OHAudio` 音频直通）。

## 目录结构

```text
harmony-fold-uvc/
├── Cargo.toml                  # Rust 工作区
├── Cargo.lock
├── apps/
│   └── uvc-probe-cli/          # 主机诊断
├── packages/
│   ├── uvc-core/               # C++ 基线与 Rust 协议包
│   ├── engine/                 # 会话引擎骨架
│   ├── harmony-ffi/            # 静态库与 C ABI
│   └── gl-shaders/             # GLSL ES 3.0
├── legacy/                     # 迁移说明
├── docs/
├── AGENTS.md
├── agentskills/
└── .github/workflows/
```

当前分支已搭建 Rust 主机骨架。鸿蒙应用仍在 `feat/fold-uvc-monitor-app` 分支。详见[模块边界](docs/architecture/README.md)和[构建指南](docs/development/README.md)。

## 快速开始

从[文档导航](docs/README.md)开始，阅读[原始规格](docs/harmony-uvc-monitor-spec.md)了解延迟预算、模块边界与审核要求。

## 开发与审核流程

[PR 规范](docs/ops/release.md) · [填写模板](.github/PULL_REQUEST_TEMPLATE.md)

1. 从上游主线创建功能分支，推送到自己的 Fork。禁止直接向 main 提交开发改动。
2. 从 Fork 功能分支向 [Natsuho-1947/harmony-fold-uvc](https://github.com/Natsuho-1947/harmony-fold-uvc) 的 `main` 提交跨仓库 PR，附中英双语说明及构建、测试结果。
3. 核对上游 CI，由氖猫（Antigravity）审核帧堆积、线程安全和资源释放，通过后方可合并。
4. 合并后[同步 Fork 和本地主线](docs/development/README.md)。版本与正式发布由上游统一管理。
