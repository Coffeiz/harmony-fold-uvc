# UVC / UAC 协议与 MS2130 采集卡调试笔记

[English](uvc-protocol-notes.en.md)

> 本笔记记录 UVC/UAC 协议关键结构与 MS2130 采集卡特征，供 `uvc-core` 与鸿蒙 USB 传输层参考。

## 1. MS2130 典型特征参考
- **USB 速率**：USB 3.0 SuperSpeed（部分线材或主机端口降级为 USB 2.0 HighSpeed）。
- **视频格式支持**：
  - **USB 3.0**：支持 `YUY2` 1080p@60fps（未压缩，画质无损、零解码延迟，带宽约 `1920 * 1080 * 2 * 60 ≈ 248.8 MB/s`）、`MJPEG` 1080p@60fps。
  - **USB 2.0**：通常仅支持 `MJPEG` 1080p@60fps（带宽受限，`YUY2` 最高约 1080p@5fps 或 720p@30fps）。
- **音频特征（UAC 1.0）**
  - 通常包含独立 Audio Control (Class `0x01`, SubClass `0x01`) 与 Audio Streaming (Class `0x01`, SubClass `0x02`) 接口。
  - 常见格式：48000 Hz / 16-bit / 2 Channels (Stereo) PCM。

## 2. UVC 关键描述符结构速查
- **Interface Association Descriptor (IAD, `bDescriptorType = 0x0B`)**：将 VideoControl (`0x0E / 0x01`) 与 VideoStreaming (`0x0E / 0x02`) 绑定为一个功能组。
- **CS_INTERFACE (`0x24`)**：
  - 在 VideoStreaming 接口中：
    - `VS_INPUT_HEADER (0x01)`：包含端点地址 `bEndpointAddress`。
    - `VS_FORMAT_UNCOMPRESSED (0x04)`：如 YUY2（GUID `32595559-0000-0010-8000-00AA00389B71`）。
    - `VS_FRAME_UNCOMPRESSED (0x05)`：宽 `wWidth`、高 `wHeight`、帧间隔列表（单位 100ns，60fps = `166666`）。
    - `VS_FORMAT_MJPEG (0x06)` 与 `VS_FRAME_MJPEG (0x07)`。

## 3. UVC Payload Header 格式
UVC 载荷以 2～12 字节的头部开始。主机读取边界可能与载荷边界不同。
- `Byte 0`：`bHeaderLength`（通常为 2 或 12）
- `Byte 1`：`bmHeaderInfo`
  - `Bit 0 (0x01)`：`FID`（Frame ID，每帧在 0 和 1 之间翻转，**用于检测新帧边界**）
  - `Bit 1 (0x02)`：`EOF`（End of Frame，当前包为该帧最后一包时置 1）
  - `Bit 2 (0x04)`：`PTS`（Presentation Time Stamp 是否存在）
  - `Bit 3 (0x08)`：`SCR`（Source Clock Reference 是否存在）
  - `Bit 6 (0x40)`：`ERR`（Error bit，置 1 时应丢弃当前帧）
  - `Bit 7 (0x80)`：`EOH`（End of Header）
