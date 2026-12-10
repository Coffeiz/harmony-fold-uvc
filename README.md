# harmony-fold-uvc

> **双语说明 / Bilingual Note**：本仓库所有文档与核心代码注释均保持**中英双语（Chinese / English）**，方便中文开发者与国际协作者阅读。

鸿蒙 7（HarmonyOS NEXT / 7）原生超低延迟 USB UVC 采集卡显示器（Fold S 随身 OLED 便携屏）Monorepo。
A native ultra-low-latency USB UVC capture card monitor for HarmonyOS NEXT / 7 (Fold S portable OLED display) in a Monorepo architecture.

## 协作分工 / Collaboration & Roles

- **架构与审核（Antigravity / 氖猫）— Architecture & Review**：
  - 把控整体架构方向、延迟预算（`< 40ms`）与模块接口契约。
    *(Own overall architecture direction, `< 40ms` latency budget, and module interface contracts.)*
  - 审核 `main` 分支与所有 Pull Request（PR）。
    *(Review `main` branch and all Pull Requests.)*
- **工程实现（DevEco Code - GLM / GPT）— Engineering Implementation**：
  - `packages/uvc-core`：C++17 UVC/UAC 描述符解析、Iso/Bulk 拼帧与无锁环形缓冲。
    *(Platform-agnostic C++17 UVC/UAC descriptor parsing, Iso/Bulk frame assembly, and lock-free ring buffer.)*
  - `packages/gl-shaders`：OpenGL ES 3.0 后处理着色器（YUY2 转 RGBA、伪 HDR、CRT 扫描线）。
    *(OpenGL ES 3.0 post-processing shaders: YUY2-to-RGBA, pseudo-HDR, CRT scanline.)*
  - `apps/fold-uvc-monitor`：鸿蒙 7 主应用（ArkTS UI、`@ohos.usbManager` 授权、`XComponent` + NAPI/NDK 管线、EGL 渲染与 `OHAudio` 音频直通）。
    *(HarmonyOS 7 main app: ArkTS UI, `@ohos.usbManager` permission, `XComponent` + NAPI/NDK pipeline, EGL rendering, and `OHAudio` passthrough.)*

## 目录结构 / Repository Structure

```text
harmony-fold-uvc/
├── docs/
│   ├── harmony-uvc-monitor-spec.md   # 架构规格与接口契约 / Architecture Spec & Interface Contracts
│   └── uvc-protocol-notes.md         # MS2130 与 UVC/UAC 调试笔记 / MS2130 & UVC/UAC Protocol Notes
├── packages/
│   ├── uvc-core/                     # C++17 核心协议与帧管线库 / C++17 Core Protocol & Frame Pipeline
│   └── gl-shaders/                   # OpenGL ES 3.0 着色器库 / OpenGL ES 3.0 Shader Library
└── apps/
    ├── fold-uvc-monitor/             # 鸿蒙 7 主应用 / HarmonyOS 7 Main App (DevEco Studio)
    └── uvc-probe-cli/                # PC 端校验与基准工具 / Optional PC Probe & Benchmark CLI
```

## 快速开始 / Quick Start

请先阅读 [docs/harmony-uvc-monitor-spec.md](docs/harmony-uvc-monitor-spec.md) 了解延迟预算、模块边界、审核红线与**中英双语规范**。
Please read [docs/harmony-uvc-monitor-spec.md](docs/harmony-uvc-monitor-spec.md) first for latency budgets, module boundaries, review checklist, and **bilingual documentation/comment conventions**.
