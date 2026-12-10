# 鸿蒙 7 原生超低延迟 USB UVC 采集卡显示器 — 架构与接口规格书

## 1. 项目定位与核心目标

- **目标设备**：折叠屏终端（Fold S），运行纯血鸿蒙 7（HarmonyOS NEXT / 7）。
- **核心场景**：通过通用 USB-C HDMI 采集卡（推荐 **MS2130** 芯片方案，支持 1080P@60Hz MJPEG/YUY2 + USB Audio），将 Switch、PS5、Steam Deck、微单相机或装机 BIOS 画面有线接入 Fold S，使其化身零网络依赖、端到端延迟 **< 40ms** 的随身 OLED 便携显示器。
- **硬件形态**：
  - **展开全屏模式**：支持 16:9 原比例、4:3 复古比例及铺满画面切换。
  - **悬停分屏模式（90°~120° 桌面迷你街机）**：上半屏纯净无遮挡显示画面，下半屏提供画面比例、伪 HDR 增强、CRT 扫描线滤镜、音量/静音与快捷截图/录屏控制台。

---

## 2. 端到端延迟预算（目标 < 40ms）

| 管线阶段 | 职责模块 | 延迟目标 | 关键约束 |
| :--- | :--- | :--- | :--- |
| 1. USB URB 异步采集 | `usb_transfer_loop.cpp` | 1 ~ 3 ms | 多 URB 并发提交（建议 8~16 个），独立高优先级线程，禁止内存分配 |
| 2. UVC 去头与拼帧 | `packages/uvc-core` | < 1 ms | 预分配帧槽位 + 无锁 SPSC 环形缓冲，严格丢弃残缺/过期帧 |
| 3. 解码 / 色彩转换 | `video_renderer.cpp` + `gl-shaders` | 4 ~ 8 ms | YUY2 走 GPU 零拷贝着色器直转；MJPEG 优先硬解或低延迟软解 |
| 4. EGL 渲染与送显 | `video_renderer.cpp` (`OHNativeWindow`) | 8 ~ 16 ms | 禁止帧队列堆积（只渲染最新帧，旧帧直接覆盖/丢弃） |
| 5. 音频直通 | `audio_passthrough.cpp` (`OHAudio`) | 10 ~ 20 ms | `AUDIOSTREAM_LATENCY_MODE_FAST`，SPSC 环形缓冲 + 欠载静音填充 |

---

## 3. Monorepo 模块边界与接口契约

### 3.1 `packages/uvc-core`（平台无关 C++17）
- **禁止依赖**：任何 HarmonyOS NDK、libusb、POSIX socket/UI 头文件。仅使用 C++17 标准库（`<cstdint>`, `<vector>`, `<atomic>`, `<string_view>`, `<span>` 等）。
- **核心组件**：
  1. `uvc_descriptor_parser`：输入原始 USB Configuration Descriptor 字节流，解析出 UVC VideoControl / VideoStreaming 接口、端点地址（`bEndpointAddress`）、传输类型（Isochronous / Bulk）、最大包大小（`wMaxPacketSize`）、以及支持的格式（MJPEG / YUY2）与分辨率/帧率列表（`vs_frame` + `dwFrameInterval`）。同时解析 UAC AudioStreaming 接口与采样率（如 48kHz 16-bit Stereo）。
  2. `uvc_frame_assembler`：逐包接收 USB 传输载荷，解析 UVC Payload Header（`bHeaderLength`、`bmHeaderInfo` 中的 FID / EOF / ERR 位），检测 FID 翻转与 EOF 标记，完成 MJPEG（校验 `0xFFD8` / `0xFFD9`）或 YUY2（校验定长字节数）拼帧。
  3. `ring_buffer.h`：模板化无锁单生产者单消费者（SPSC）环形队列，用于：
     - 视频帧零拷贝槽位传递（USB 采集线程 -> 解码/渲染线程，支持“新帧覆盖最旧未读帧”以防延迟堆积）。
     - 音频 PCM 字节流传递（USB 采集线程 -> `OHAudio` 回调线程）。

### 3.2 `packages/gl-shaders`（OpenGL ES 3.0）
- 所有着色器均基于 `#version 300 es`。
- 统一顶点输入：`layout(location = 0) in vec2 aPos;`、`layout(location = 1) in vec2 aTexCoord;`。
- 统一裁剪/比例控制：由 `passthrough.vert` 通过 `uniform vec2 uScale;`（或 `uTransform` 矩阵）实现 16:9 / 4:3 / 铺满缩放，避免在 CPU 侧缩放像素。
- 片元着色器职责：
  - `yuy2_to_rgba.frag`：将打包在 `GL_RGBA8` 纹理中的 YUY2（每像素承载 `Y0 U Y1 V` 四个字节）按 BT.601 / BT.709 矩阵转换为 RGBA。
  - `pseudo_hdr.frag`：在 OLED 上对 SDR 信号进行可调强度的局部对比度与 S 曲线伽马增强。
  - `crt_scanline.frag`：复古主机 4:3 模式可选扫描线与微弱暗角效果。

### 3.3 `apps/fold-uvc-monitor`（鸿蒙 7 应用端 — DevEco Code 实现，氖猫审核）
- **ArkTS 层**：
  - `module.json5` + `usb_device_filter.xml`：声明 `ohos.permission.USB` 及 UVC 设备过滤（Video Class `0x0E`）。
  - `UsbDeviceHelper.ets`：监听 USB 插拔、请求用户授权（`requestRight`）、打开设备并获取 `usbFd` 传递给 Native 层；拔出或退后台时安全关闭管线。
  - `Index.ets`：使用 `XComponent`（`type: XComponentType.SURFACE`）承载画面；监听折叠屏折角/折叠状态（`@ohos.display`），在半折叠悬停态自动切换为上下分屏布局。
- **Native NAPI / NDK 层**：
  - `napi_init.cpp`：暴露 `startCapture(usbFd, surfaceId, config)` / `stopCapture()` / `setFilterMode(...)` / `setAspectRatio(...)` 等方法给 ArkTS。
  - `usb_transfer_loop.cpp`：接管 `usbFd`（注意：不要在 Native 层重复 `close(fd)` 若 ArkTS 仍持有管理权，需明确所有权），解析描述符并选择最优 Alternate Setting（匹配 `wMaxPacketSize`），提交异步 URB 喂给 `uvc_frame_assembler`。
  - `video_renderer.cpp`：从环形缓冲取最新完整帧，渲染至 `OHNativeWindow`（EGL + `gl-shaders`）。
  - `audio_passthrough.cpp`：通过 `OH_AudioStreamBuilder` 创建低延迟 `OH_AudioRenderer`，从音频环形缓冲读取 PCM 填充回调。

---

## 4. 鸿蒙端代码审核清单（氖猫 Review Checklist）

DevEco Code 提交的鸿蒙端代码需满足以下要求：
1. **延迟与缓冲**：渲染线程严禁积压帧队列；当生产者速度高于消费者时，必须丢弃旧帧只保留最新帧。
2. **线程安全**：USB 回调/传输线程严禁调用 ArkTS NAPI 接口或持重锁；仅向 SPSC `RingBuffer` 写入数据。
3. **生命周期**：`onPageHide` / `aboutToDisappear` / USB 拔出事件必须幂等停止线程并释放 `OHNativeWindow`、`EGLContext`、`OH_AudioRenderer`。
4. **权限与设备兼容**：不能假设采集卡一定是 MS2130 的固定 VID/PID，必须通过 `uvc-core` 动态解析描述符选择格式与端点。
