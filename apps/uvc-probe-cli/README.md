# uvc-probe-cli

PC/macOS command-line diagnostic and benchmark tool for `uvc-core`: inspects
raw USB UVC/UAC descriptors, verifies `StreamSelector` / `Probe/Commit`
negotiation, and (when `libusb-1.0` is installed) benchmarks real capture cards
such as MS2130 before testing on HarmonyOS hardware.
面向 `uvc-core` 的 PC/macOS 命令行诊断与基准工具：解析原始 USB UVC/UAC
描述符、校验 `StreamSelector` / `Probe/Commit` 协商，并在安装 `libusb-1.0` 时
对 MS2130 等真实采集卡进行帧率与拼帧基准测试，无需每次都在鸿蒙真机盲调。

## Build / 构建

```bash
cmake -S apps/uvc-probe-cli -B build/uvc-probe-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build/uvc-probe-cli
```

If `libusb-1.0` is available via `pkg-config` (`brew install libusb` on macOS
or `apt install libusb-1.0-0-dev` on Ubuntu), `--live` USB capture mode is
enabled automatically.
若系统已通过 `pkg-config` 提供 `libusb-1.0`（macOS 上 `brew install libusb` 或
Ubuntu 上 `apt install libusb-1.0-0-dev`），将自动启用 `--live` 实卡采集模式。

## Usage / 用法

```bash
# Built-in self-test & FrameAssembler throughput sanity check / 内置自检与拼帧吞吐检查
./build/uvc-probe-cli/uvc_probe_cli --self-test

# Inspect a dumped binary USB Configuration Descriptor / 解析导出的二进制配置描述符
./build/uvc-probe-cli/uvc_probe_cli --dump path/to/config_desc.bin

# Live capture benchmark on the first detected UVC device (requires libusb-1.0)
# 对首个检测到的 UVC 设备执行实时采集基准测试（需 libusb-1.0）
./build/uvc-probe-cli/uvc_probe_cli --live --seconds 5
```
