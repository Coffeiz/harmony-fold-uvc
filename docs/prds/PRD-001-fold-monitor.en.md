# PRD 001 · Portable HDMI monitor

[中文](PRD-001-fold-monitor.md)

2026-12-17 · Draft

## Goal

A Fold S user connects an HDMI source through a UVC card and watches a live preview offline. P0 validates video feasibility. Audio passthrough, effects and distribution remain outside P0.

## User flow and acceptance

1. Connect and authorize. Show missing device, denied permission and unsupported mode separately. Allow retry without relaunch.
2. Display changing source content. Record actual resolution, format, delivered FPS and drops. Target 1080p60 input and under 40 ms end-to-end latency. A test pattern or a card's no-signal screen alone cannot qualify.
3. Unplug, reconnect and recreate the surface. Verify preview resumes with one session and no stale frame callbacks. Repeat stop without a crash.

[Decision](../adr/0001-rust-engine.en.md) · [Validation](../testing/p0.en.md)
