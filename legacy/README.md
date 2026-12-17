# 历史实现迁移

[English](README.en.md)

P0 期间这里仅保存迁移说明。C++ 对照实现仍在 [uvc-core](../packages/uvc-core/README.md)，不要复制第二份源码。

通过 [P0](../docs/testing/p0.md)、[P1 差异测试](../docs/testing/README.md)和相关真机回归后，再单独审核迁移到 `legacy/uvc-core-cpp/` 的改动。保留基线 SHA，移动 CMake、头文件、C++ 源码及测试，保留 Rust 包原路径。同步检查 CLI、鸿蒙宿主、CI 和文档中的路径，确保迁移可独立回退。
