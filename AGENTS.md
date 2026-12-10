# harmony-fold-uvc — AI Contributor Rules
# harmony-fold-uvc — AI 协作者规则

These instructions apply to every AI coding agent and human contributor working in this repository.
本规则适用于在本仓库中工作的所有 AI 编程 Agent 与人类协作者。

## Language and documentation format
## 语言与文档格式

- Write project documentation and public API/key logic comments bilingually: English first, followed immediately by the corresponding Chinese translation (paragraph-level pairing).
  项目文档以及公共 API / 关键逻辑注释统一采用段落级双语格式：英文在前，紧接对应的中文译文。
- Keep code, identifiers, API names, CLI commands, filenames, standards, and established technical terms unchanged where translation would reduce precision.
  若翻译会降低准确性，代码、标识符、API 名称、命令、文件名、标准名称和既有技术术语保留原文。
- Do not create separate English and Chinese copies unless explicitly requested.
  除非明确要求，否则不要分别维护中英文副本。

## Roles and multi-agent collaboration
## 角色分工与多智能体协作

- **DevEco Code (GLM / GPT) — Engineering Implementer / 工程实现方**：
  Implements `packages/uvc-core`, `packages/gl-shaders`, and `apps/fold-uvc-monitor` in DevEco Studio, and verifies builds/tests.
  负责在 DevEco Studio 中编写 `packages/uvc-core`、`packages/gl-shaders` 与 `apps/fold-uvc-monitor` 代码，并完成编译与测试验证。
- **Antigravity (Neon Cat / 氖猫) — Architect & Required Reviewer / 架构师与必需审核方**：
  Owns overall architecture, `< 40ms` latency budget, interface contracts, and reviews `main` and all Pull Requests.
  负责把控整体架构方向、`< 40ms` 延迟预算、接口契约，并审核 `main` 分支与所有 Pull Request。
- Use GitHub Issues, Pull Requests, and review comments as the shared communication record; do not rely on private model conversations or hidden context.
  使用 GitHub Issues、Pull Requests 和审查评论作为共享沟通记录；不得依赖模型私有对话或隐藏上下文。

## Protected main and PR workflow
## 主分支保护与 PR 工作流

1. **Never push directly to `main` or merge a Pull Request without explicit review and user approval.**
   **禁止直接向 `main` 推送代码，也不得未经审核与用户明确批准合并 Pull Request。**
2. **All changes must use a named development branch and a focused PR** (e.g., `feat/uvc-core-and-shaders`, `feat/harmony-usb-skeleton`, `feat/av-passthrough-pipeline`, `feat/fold-hover-ui`, `fix/...`).
   **所有修改必须使用命名明确的开发分支和聚焦 PR**（例如 `feat/uvc-core-and-shaders`、`feat/harmony-usb-skeleton`、`feat/av-passthrough-pipeline`、`feat/fold-hover-ui`、`fix/...`）。
3. **The PR is the pending-review area**; do not create a separate `pending/` or `incoming/` folder or duplicate files for review.
   **PR 本身就是待审查区**；不得创建单独的 `pending/` 或 `incoming/` 文件夹，也不得为了审查复制文件。
4. **Antigravity (Neon Cat / 氖猫) is the required reviewer** before any PR can be merged into `main`. If review comments request changes, push fixes to the same PR branch until approved.
   **任何 PR 合并进 `main` 前必须经过氖猫（Antigravity）审核通过**。若审查提出修改意见，请在原 PR 分支继续提交修复直至通过。

## Engineering and review rules
## 工程与审核红线

1. **Zero frame buildup (< 40ms target) / 严禁帧堆积（目标 < 40ms）**：
   The renderer must only consume the latest complete frame; drop older frames when the producer outpaces the consumer. Never use unbounded queues or triple-buffering buildup.
   渲染线程只消费最新完整帧；生产者更快时必须丢弃旧帧，严禁无界队列或三缓冲堆积。
2. **Lock-free USB capture thread / USB 采集线程零阻塞**：
   Never allocate heap memory, hold heavy locks, or call ArkTS NAPI from the USB transfer/callback thread; write only to lock-free SPSC `RingBuffer`s.
   USB 异步采集/回调线程严禁 `malloc`、持重锁或调用 ArkTS NAPI，仅向无锁 SPSC `RingBuffer` 写入数据。
3. **No hardcoded VID/PID / 禁止写死设备型号**：
   Never hardcode MS2130 VID/PID or endpoint numbers; dynamically parse USB descriptors via `uvc-core`.
   禁止硬编码 MS2130 的 VID/PID 或端点号，必须通过 `uvc-core` 动态解析 USB 描述符。
4. **Idempotent lifecycle teardown / 生命周期幂等释放**：
   On background, page destroy, or USB unplug, cleanly and idempotently stop threads and release `OHNativeWindow`, `EGLContext`, `OH_AudioRenderer`, and file descriptors.
   页面退后台、销毁或 USB 拔出时，必须幂等停止所有线程并安全释放 `OHNativeWindow`、`EGLContext`、`OH_AudioRenderer` 与文件描述符。
5. **Keep `packages/uvc-core` pure C++17 / 保持 `uvc-core` 纯净**：
   Do not include any HarmonyOS NDK, libusb, or OS-specific headers in `packages/uvc-core`.
   `packages/uvc-core` 严禁引入任何鸿蒙 NDK、libusb 或系统特定头文件，保持纯 C++17。
6. **Verify before claiming / 先验证再声明**：
   Do not claim a build, test, device capability, API, or integration works unless it has actually been verified; report exact commands and results in the PR description.
   未经实际验证，不得声称构建、测试、设备能力、API 或集成可用；请在 PR 描述中如实报告执行的命令与结果。
