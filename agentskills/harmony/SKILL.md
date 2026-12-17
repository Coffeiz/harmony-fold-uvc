---
name: harmony
description: USB 授权、原生桥接、渲染与音频适配
---

# USB 授权、原生桥接、渲染与音频适配

追踪 startSession 实参，区分 ArkTS 推送、usbfs 和 DDK。先记录失败接口与返回码，再判断权限原因。参见 [P0](../../docs/testing/p0.md)。

由单一渲染线程管理 EGL 和 GL 对象。仅传递命令与帧使用权。表面失效时停止提交、等待回调结束、在渲染线程释放 GPU 资源，最后释放窗口。音频回调不分配、不阻塞。
