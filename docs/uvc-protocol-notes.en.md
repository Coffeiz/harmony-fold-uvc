# UVC / UAC protocol and MS2130 capture card notes

[中文](uvc-protocol-notes.md)

> Reference for `uvc-core` and the HarmonyOS USB transport.

## 1. Typical MS2130 characteristics

- USB 3.0 SuperSpeed can fall back to USB 2.0 HighSpeed depending on the host port and cable.
- USB 3.0 supports 1080p60 MJPEG and uncompressed YUY2. YUY2 needs no decoding and consumes about `1920 * 1080 * 2 * 60 ≈ 248.8 MB/s`.
- USB 2.0 typically requires MJPEG for 1080p60. The reference estimates around 5 fps at 1080p or 30 fps at 720p for YUY2.
- UAC 1.0 typically exposes separate Audio Control (class `0x01`, subclass `0x01`) and Audio Streaming (class `0x01`, subclass `0x02`) interfaces. A common format is 48000 Hz, 16-bit stereo PCM.

## 2. Key UVC descriptors

The Interface Association Descriptor (IAD, `bDescriptorType = 0x0B`) groups VideoControl (`0x0E / 0x01`) and VideoStreaming (`0x0E / 0x02`).

VideoStreaming uses these `CS_INTERFACE` (`0x24`) descriptors.

- `VS_INPUT_HEADER (0x01)` contains `bEndpointAddress`.
- `VS_FORMAT_UNCOMPRESSED (0x04)` includes formats such as YUY2 (GUID `32595559-0000-0010-8000-00AA00389B71`).
- `VS_FRAME_UNCOMPRESSED (0x05)` lists `wWidth`, `wHeight` and frame intervals in 100 ns units (`166666` for approximately 60 fps).
- `VS_FORMAT_MJPEG (0x06)` and `VS_FRAME_MJPEG (0x07)` describe MJPEG formats and frames.

## 3. UVC payload header

A UVC payload starts with a 2–12 byte header. Host reads may cross payload boundaries.

- `Byte 0` holds `bHeaderLength`, typically 2 or 12.
- `Byte 1` holds `bmHeaderInfo`.
  - Bit 0 (`0x01`) — `FID` toggles at each frame boundary.
  - Bit 1 (`0x02`) — `EOF` marks the final packet of a frame.
  - Bit 2 (`0x04`) — `PTS` indicates a presentation timestamp.
  - Bit 3 (`0x08`) — `SCR` indicates a source clock reference.
  - Bit 6 (`0x40`) — `ERR` instructs the receiver to drop the frame.
  - Bit 7 (`0x80`) — `EOH` marks the end of the header.
