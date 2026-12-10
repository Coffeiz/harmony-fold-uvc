# 鸿蒙 7 原生超低延迟 USB UVC 采集卡显示器 — 架构与接口规格书
# HarmonyOS 7 Native Ultra-Low-Latency USB UVC Monitor — Architecture & Spec

> **双语规范 / Bilingual Convention**：本仓库内的所有文档、公共头文件 API 注释、关键逻辑注释与 PR 说明均需保持**中英双语标注**，方便中文使用者与 AI/开发者无障碍阅读。

---

## 1. 项目定位与核心目标 / Project Positioning & Core Goals

- **目标设备 / Target Device**：折叠屏终端（Fold S），运行纯血鸿蒙 7（HarmonyOS NEXT / 7）。
- **核心场景 / Core Scenario**：通过通用 USB-C HDMI 采集卡（推荐 **MS2130** 芯片方案，支持 1080P@60Hz MJPEG/YUY2 + USB Audio），将 Switch、PS5、Steam Deck、微单相机或装机 BIOS 画面有线接入 Fold S，使其化身零网络依赖、端到端延迟 **< 40ms** 的随身 OLED 便携显示器。
  *(Connect Switch, PS5, Steam Deck, mirrorless cameras, or PC BIOS via a USB-C HDMI capture card such as MS2130, turning Fold S into a zero-network, `< 40ms` end-to-end portable OLED monitor.)*
- **硬件形态 / Form Factors**：
  - **展开全屏模式 / Unfolded Fullscreen**：支持 16:9 原比例、4:3 复古比例及铺满画面切换。*(Supports 16:9 native, 4:3 retro, and fill-screen scaling.)*
  - **悬停分屏模式 / Hover Split-Screen (90°~120° Desktop Mini Arcade)**：上半屏纯净无遮挡显示画面，下半屏提供画面比例、伪 HDR 增强、CRT 扫描线滤镜、音量/静音与快捷截图/录屏控制台。*(Clean unobstructed video on the top half; aspect ratio, pseudo-HDR, CRT scanline, volume/mute, and capture controls on the bottom half.)*

---

## 2. 端到端延迟预算 / End-to-End Latency Budget (Target < 40ms)

| 管线阶段 / Pipeline Stage | 职责模块 / Module | 延迟目标 / Target | 关键约束 / Key Constraints |
| :--- | :--- | :--- | :--- |
| 1. USB URB 异步采集 *(Async Capture)* | `usb_transfer_loop.cpp` | 1 ~ 3 ms | 多 URB 并发提交（建议 8~16 个），独立高优先级线程，禁止内存分配 *(8-16 concurrent URBs, dedicated high-priority thread, no heap alloc)* |
| 2. UVC 去头与拼帧 *(Header Strip & Frame Assembly)* | `packages/uvc-core` | < 1 ms | 预分配帧槽位 + 无锁 SPSC 环形缓冲，严格丢弃残缺/过期帧 *(Pre-allocated slots + lock-free SPSC ring buffer, drop incomplete/stale frames)* |
| 3. 解码 / 色彩转换 *(Decode / Color Conversion)* | `video_renderer.cpp` + `gl-shaders` | 4 ~ 8 ms | YUY2 走 GPU 零拷贝着色器直转；MJPEG 优先硬解或低延迟软解 *(YUY2 via GPU shader; MJPEG via HW decoder or low-latency SW)* |
| 4. EGL 渲染与送显 *(EGL Render & Present)* | `video_renderer.cpp` (`OHNativeWindow`) | 8 ~ 16 ms | 禁止帧队列堆积（只渲染最新帧，旧帧直接覆盖/丢弃）*(No frame queue buildup; always render latest frame and drop older ones)* |
| 5. 音频直通 *(Audio Passthrough)* | `audio_passthrough.cpp` (`OHAudio`) | 10 ~ 20 ms | `AUDIOSTREAM_LATENCY_MODE_FAST`，SPSC 环形缓冲 + 欠载静音填充 *(Fast latency mode, SPSC ring buffer + silence fill on underrun)* |

---

## 3. Monorepo 模块边界与接口契约 / Module Boundaries & Interface Contracts

### 3.1 `packages/uvc-core`（平台无关 C++17 / Platform-Agnostic C++17）
- **禁止依赖 / Forbidden Dependencies**：任何 HarmonyOS NDK、libusb、POSIX socket/UI 头文件。仅使用 C++17 标准库。*(No HarmonyOS NDK, libusb, or OS-specific headers; C++17 STL only.)*
- **核心组件 / Core Components**：
  1. `uvc_descriptor_parser`：解析原始 USB Configuration Descriptor，提取 VideoControl/VideoStreaming 接口、端点地址（`bEndpointAddress`）、传输类型（Isochronous / Bulk）、最大包大小（`wMaxPacketSize`）、格式（MJPEG / YUY2）与分辨率/帧率列表；同时解析 UAC AudioStreaming 接口与采样率（如 48kHz 16-bit Stereo）。
     *(Parses raw USB Configuration Descriptors for UVC VC/VS interfaces, endpoints, Iso/Bulk types, `wMaxPacketSize`, MJPEG/YUY2 formats, resolutions/FPS, plus UAC AudioStreaming formats.)*
  2. `uvc_frame_assembler`：逐包解析 UVC Payload Header（`bHeaderLength`、`bmHeaderInfo` 中的 FID / EOF / ERR 位），检测 FID 翻转与 EOF 标记，完成 MJPEG（校验 `0xFFD8` / `0xFFD9`）或 YUY2（校验定长字节数）拼帧。
     *(Strips UVC payload headers, tracks FID toggle / EOF / ERR bits, and assembles complete MJPEG or YUY2 frames.)*
  3. `ring_buffer.h`：模板化无锁单生产者单消费者（SPSC）环形队列，支持视频帧槽位零拷贝覆盖传递与音频 PCM 字节流传递。
     *(Templated lock-free SPSC ring buffer for zero-copy video frame slots with overwrite-on-full and PCM audio streaming.)*

### 3.2 `packages/gl-shaders`（OpenGL ES 3.0）
- 所有着色器均基于 `#version 300 es`。*(All shaders target `#version 300 es`.)*
- 统一顶点输入：`layout(location = 0) in vec2 aPos;`、`layout(location = 1) in vec2 aTexCoord;`。
- `passthrough.vert` 通过 `uniform vec2 uScale;` 实现 16:9 / 4:3 / 铺满缩放。*(Aspect ratio scaling via `uScale` in vertex shader.)*
- 片元着色器 / Fragment Shaders：
  - `yuy2_to_rgba.frag`：将打包在 `GL_RGBA8` 纹理中的 YUY2（`Y0 U Y1 V`）按 BT.601 / BT.709 矩阵转换为 RGBA。
  - `pseudo_hdr.frag`：OLED 局部对比度与 S 曲线伪 HDR 增强。*(Local contrast & S-curve pseudo-HDR for OLED.)*
  - `crt_scanline.frag`：复古主机 4:3 模式可选扫描线与微弱暗角效果。*(Optional CRT scanline & subtle vignette for 4:3 retro mode.)*

### 3.3 `apps/fold-uvc-monitor`（鸿蒙 7 应用端 / HarmonyOS 7 App — DevEco Code 实现，氖猫审核）
- **ArkTS 层 / ArkTS Layer**：
  - `module.json5` + `usb_device_filter.xml`：声明 `ohos.permission.USB` 及 UVC 设备过滤（Video Class `0x0E`）。
  - `UsbDeviceHelper.ets`：监听 USB 插拔、请求授权（`requestRight`）、打开设备并获取 `usbFd` 传递给 Native 层；拔出或退后台时安全关闭管线。
  - `Index.ets`：`XComponent`（`XComponentType.SURFACE`）承载画面；监听折叠屏折角/折叠状态（`@ohos.display`），在半折叠悬停态自动切换上下分屏。
- **Native NAPI / NDK 层**：
  - `napi_init.cpp`：暴露 `startCapture(usbFd, surfaceId, config)` / `stopCapture()` / `setFilterMode(...)` / `setAspectRatio(...)` 等方法给 ArkTS。
  - `usb_transfer_loop.cpp`：接管 `usbFd`（明确 fd 关闭所有权，避免重复 `close`），解析描述符并选择最优 Alternate Setting，提交异步 URB 喂给 `uvc_frame_assembler`。
  - `video_renderer.cpp`：从环形缓冲取最新完整帧，通过 EGL + `gl-shaders` 渲染至 `OHNativeWindow`。
  - `audio_passthrough.cpp`：通过 `OH_AudioStreamBuilder` 创建低延迟 `OH_AudioRenderer`，从音频环形缓冲读取 PCM 填充回调。

---

## 4. 鸿蒙端代码审核清单 / PR Review Checklist

DevEco Code 提交的 PR 需满足以下全部红线：
All PRs submitted by DevEco Code must satisfy these requirements:

1. **延迟与缓冲 / Latency & Buffering**：渲染线程严禁积压帧队列；生产者更快时必须丢弃旧帧只保留最新帧。*(Never queue stale frames; drop old frames when producer outpaces renderer.)*
2. **线程安全 / Thread Safety**：USB 回调/传输线程严禁调用 ArkTS NAPI 接口、堆分配或持重锁；仅向 SPSC `RingBuffer` 写入数据。*(USB thread must not call NAPI, allocate heap memory, or hold heavy locks.)*
3. **生命周期 / Lifecycle Idempotency**：`onPageHide` / `aboutToDisappear` / USB 拔出事件必须幂等停止线程并释放 `OHNativeWindow`、`EGLContext`、`OH_AudioRenderer`。*(Clean, idempotent teardown on background/unplug.)*
4. **设备兼容性 / Device Compatibility**：禁止写死 MS2130 的固定 VID/PID，必须通过 `uvc-core` 动态解析描述符选择格式与端点。*(Never hardcode VID/PID; parse descriptors dynamically via `uvc-core`.)*
5. **双语注释 / Bilingual Annotations**：新增公共接口、关键数据结构与文档需附带中英双语注释。*(New public APIs, key structs, and docs must include Chinese/English annotations.)*
