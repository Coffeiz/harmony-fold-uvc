# harmony-fold-uvc

鸿蒙 7（HarmonyOS NEXT / 7）原生超低延迟 USB UVC 采集卡显示器（Fold S 随身 OLED 便携屏）Monorepo。

## 协作分工

- **平台无关核心 & 架构审核（Antigravity / 氖猫）**：
  - `packages/uvc-core`：C++17 UVC/UAC 描述符解析、Isochronous/Bulk 拼帧、无锁环形缓冲与单元测试。
  - `packages/gl-shaders`：OpenGL ES 3.0 后处理着色器（YUY2 转 RGBA、伪 HDR、CRT 扫描线）。
  - `apps/uvc-probe-cli`：PC 端描述符校验与帧率/延迟基准工具。
  - 鸿蒙端代码（ArkTS / NAPI / NDK）架构规范制定与 Code Review。
- **鸿蒙端应用开发（DevEco Code - GLM / GPT）**：
  - `apps/fold-uvc-monitor`：ArkTS UI（全屏 / 90°~120° 悬停分屏控制台）、`@ohos.usbManager` 授权与 `usbFd` 获取、NAPI 桥接、USB 异步传输循环、`OH_VideoDecoder` / EGL 渲染与 `OHAudio` 音频直通。

## 目录结构

```text
harmony-fold-uvc/
├── docs/
│   ├── harmony-uvc-monitor-spec.md   # 架构规格与模块接口契约
│   └── uvc-protocol-notes.md         # MS2130 描述符与抓包调试笔记
├── packages/
│   ├── uvc-core/                     # C++17 核心协议与帧管线库
│   └── gl-shaders/                   # OpenGL ES 3.0 着色器库
└── apps/
    ├── fold-uvc-monitor/             # 鸿蒙 7 主应用（DevEco Studio 工程）
    └── uvc-probe-cli/                # PC 端校验与基准工具
```

## 快速开始

请先阅读 [docs/harmony-uvc-monitor-spec.md](docs/harmony-uvc-monitor-spec.md) 了解延迟预算、模块边界与接口契约。
