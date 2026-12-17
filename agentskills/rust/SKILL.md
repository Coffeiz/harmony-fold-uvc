---
name: rust
description: Rust 模块、交叉编译与 C ABI
---

# Rust 模块、交叉编译与 C ABI

从根 Cargo.toml 核对成员。依赖方向为 harmony-ffi → engine → uvc-core。修改 ABI 时同步检查头文件和 C++ 调用测试，按[开发指南](../../docs/development/README.md)验证。

可移植 crate 不引入 OHOS。真机实验先用 CMake 将 aarch64-unknown-linux-ohos 静态库链接到 Node-API 动态库。记录 rustc、SDK、目标、链接器及最终 HAP 的 ABI。

使用不透明句柄或固定位宽的 repr(C) 结构。明确所有权、长度、对齐、回调线程和销毁顺序。记录每处 unsafe 的安全前提，禁止跨 FFI 展开异常。在校验入口测试空值、截断和过期输入。
