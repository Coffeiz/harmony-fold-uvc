# harmony-fold-uvc

[English](README.en.md)

> [!WARNING]
> **项目状态：已停止维护 / 归档（2026-12-12）**
>
> 由于应用市场已有成熟同类应用，且个人开发者获取鸿蒙 USB 相关权限签名需要付费认证，本项目已停止继续开发。仓库予以保留作为技术归档与参考：其中 `main` 分支的 `packages/uvc-core`、`packages/gl-shaders` 与 `apps/uvc-probe-cli` 为已通过本地测试的平台无关 C++17 / GLSL ES 3.0 可复用组件；未经鸿蒙真机编译验证的应用层草稿保留在 `feat/fold-uvc-monitor-app` 分支。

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

1. **禁止直接向 `main` 推送代码**：所有开发必须在独立分支进行（如 `feat/uvc-core`、`feat/harmony-usb-skeleton`、`fix/...`）。
2. **提交 Pull Request**：每个里程碑或功能完成后，向 `main` 发起 PR，并附上改动说明（中英双语）与编译/测试结果。
3. **等待审核后合并**：所有 PR 必须由 **氖猫（Antigravity）** 审核通过（确认无延迟堆积、线程安全与内存泄漏问题）后，才允许合并进 `main`。
