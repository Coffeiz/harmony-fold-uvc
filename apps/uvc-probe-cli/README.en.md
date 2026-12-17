# uvc-probe-cli

[中文](README.md)

PC/macOS command-line diagnostic and benchmark tool for `uvc-core`: inspects
raw USB UVC/UAC descriptors, verifies `StreamSelector` / `Probe/Commit`
negotiation, and (when `libusb-1.0` is installed) benchmarks real capture cards
such as MS2130 before testing on HarmonyOS hardware.

## Build

```bash
cmake -S apps/uvc-probe-cli -B build/uvc-probe-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build/uvc-probe-cli
```

If `libusb-1.0` is available via `pkg-config` (`brew install libusb` on macOS
or `apt install libusb-1.0-0-dev` on Ubuntu), `--live` USB capture mode is
enabled automatically.

## Usage

```bash
# Built-in self-test & FrameAssembler throughput sanity check
./build/uvc-probe-cli/uvc_probe_cli --self-test

# Inspect a dumped binary USB Configuration Descriptor
./build/uvc-probe-cli/uvc_probe_cli --dump path/to/config_desc.bin

# Live capture benchmark on the first detected UVC device (requires libusb-1.0)
./build/uvc-probe-cli/uvc_probe_cli --live --seconds 5
```
