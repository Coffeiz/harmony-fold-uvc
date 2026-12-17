# Device history

[中文](device-history.md)

These are commit authors' observations from the app branch. Recheck with `git show -s --format=%B <sha>`. No current device acceptance is implied.

| SHA | Observation |
| --- | --- |
| `6aab65e` | SPN-W52 API 26 exposed two built-in cameras only. usbfs Bulk EPROTO, DDK 201. |
| `f397bd7` | UGREEN 25773 via usbSubmitTransfer showed a 1080p no-signal screen. |
| `3e43434` | Shared-memory MJPEG decode reported 54–60 FPS at 1080p over 90 s. |
| `f17f68f` | Out-of-order completion caused flicker. |
| `2c0c77a` | Four in-flight requests reordered by submission, framing and reconnect changes. |

Earlier FPS and OSD figures do not qualify the latest revision or establish end-to-end latency. Recheck moving content and recovery in [P0](../testing/p0.en.md).
