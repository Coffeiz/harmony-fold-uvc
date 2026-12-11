# fold-uvc-monitor

HarmonyOS NEXT / 7 native ultra-low-latency USB UVC capture monitor application
for Fold S. Consumes `packages/uvc-core` and `packages/gl-shaders`.
面向 Fold S 的鸿蒙 7 原生超低延迟 USB UVC 采集卡显示器应用。直接消费
`packages/uvc-core` 与 `packages/gl-shaders`。

## Real-device build & checklist / 真机编译与检查项

1. Open `apps/fold-uvc-monitor` in **DevEco Studio**.
   在 **DevEco Studio** 中打开 `apps/fold-uvc-monitor`。
2. Ensure the compatible SDK version in `build-profile.json5` matches your
   Fold S HarmonyOS 7 SDK (`compatibleSdkVersion` / `compileSdkVersion`).
   确认 `build-profile.json5` 中的 `compatibleSdkVersion` / `compileSdkVersion`
   与 Fold S 真机的鸿蒙 7 SDK 对齐。
3. Check USB transport permissions on target ROM:
   - `usb_transfer_loop.cpp` implements `usbfs` async URB ioctls over `usbFd`
     (zero-copy, lowest overhead). If SELinux blocks `USBDEVFS_SUBMITURB` on
     non-debug builds, switch `USB_BACKEND_USBFS` to HarmonyOS USB DDK
     (`OH_Usb_SendPipeRequest`).
   检查目标系统 USB 权限：`usb_transfer_loop.cpp` 默认基于 `usbFd` 走
   `usbfs` 异步 URB（零拷贝、最低延迟）；若正式版 ROM 的 SELinux 拦截
   `USBDEVFS_SUBMITURB`，可在 `CMakeLists.txt` 切换至 USB DDK 后端。
