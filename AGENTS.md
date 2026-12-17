# harmony-fold-uvc — AI 协作者规则

本规则适用于在本仓库中工作的所有 AI 编程 Agent 与人类协作者。

## 任务导航

修改前按领域阅读对应技能，跨层任务组合使用。先看[文档导航](docs/README.md)和[模块边界](docs/architecture/README.md)。

| 技能 | 范围 |
| --- | --- |
| [frontend](agentskills/frontend/SKILL.md) | 鸿蒙界面、折叠布局与组件生命周期 |
| [backend](agentskills/backend/SKILL.md) | 本地引擎、会话状态与帧所有权 |
| [rust](agentskills/rust/SKILL.md) | Rust 模块、交叉编译与 C ABI |
| [harmony](agentskills/harmony/SKILL.md) | USB 授权、原生桥接、渲染与音频适配 |
| [testing](agentskills/testing/SKILL.md) | 主机测试、差异测试与真机验收 |
| [documents](agentskills/documents/SKILL.md) | 架构决策、产品需求、指南与验证报告 |
| [release](agentskills/release/SKILL.md) | PR 准备、CI 审核与发布证据 |

## 目录边界

应用放在 `apps/`，可复用模块统一放在 `packages/`，新增 Rust 包在根 Cargo.toml 显式登记。P0 期间 `packages/uvc-core/rust/` 与 C++ 基线共存，保持 CMake、CLI 和 CI 路径不变。迁移规则见 [legacy](legacy/README.md)。

## 重启条件

[ADR 0001](docs/adr/0001-rust-engine.md) 定义目标架构。[P0](docs/testing/p0.md) 期间保留上游 C++ 基线，分别记录开发状态与真机验收结果。实验在独立分支进行。替换模块前须通过 [P1 差异测试](docs/testing/README.md)。

EGL 上下文、纹理、FBO 和渲染循环由同一专用线程管理。禁止跨 Rust 线程传递裸图形句柄。交付时用仓库相对目录树列出变更文件，说明验证结果及缺口。

## 语言与文档格式

- AGENTS.md 和 SKILL.md 仅维护中文。
- 其余 Markdown 文档使用中文原名和同目录英文版，例如 `README.md` 与 `README.en.md`。两版同步维护，标题下互链，正文优先链接同语种文档。
- 公共 API 与关键逻辑的代码注释保留原有中英双语规范。保留标识符、命令和标准术语原文。

## 角色分工与多智能体协作

- **DevEco Code (GLM / GPT) — 工程实现方**
  负责在 DevEco Studio 中编写 `packages/uvc-core`、`packages/gl-shaders` 与 `apps/fold-uvc-monitor` 代码，并完成编译与测试验证。
- **Antigravity（氖猫）— 架构师与必需审核方**
  负责把控整体架构方向、`< 40ms` 延迟预算、接口契约，并审核 `main` 分支与所有 Pull Request。
- 使用 GitHub Issues、Pull Requests 和审查评论作为共享沟通记录；不得依赖模型私有对话或隐藏上下文。

## 主分支保护与 PR 工作流

创建、更新或审核 PR 前阅读[发版与 PR 规范](docs/ops/release.md)，按[模板](.github/PULL_REQUEST_TEMPLATE.md)完整填写。

- 原项目仓库的 `main` 是唯一正式主线，由该仓库统一管理正式 CI、版本、标签与发布。
- Fork 贡献者将开发提交推送到自己的功能分支，向原项目主线提交跨仓库 PR。操作前核对实际远端地址和仓库关系。
- Fork 的 main 只跟随上游。开始新工作前及上游合并后按[开发指南](docs/development/README.md)同步，分叉时停止并检查差异。

1. **禁止直接向 `main` 推送代码，也不得未经审核与用户明确批准合并 Pull Request。**
2. **所有修改必须使用命名明确的开发分支和聚焦 PR**（例如 `feat/uvc-core-and-shaders`、`feat/harmony-usb-skeleton`、`feat/av-passthrough-pipeline`、`feat/fold-hover-ui`、`fix/...`）。
3. **PR 本身就是待审查区**；不得创建单独的 `pending/` 或 `incoming/` 文件夹，也不得为了审查复制文件。
4. **任何 PR 合并进 `main` 前必须经过氖猫（Antigravity）审核通过**。若审查提出修改意见，请在原 PR 分支继续提交修复直至通过。

## 工程与审核红线

1. **严禁帧堆积（目标 < 40ms）**：
   渲染线程只消费最新完整帧；生产者更快时必须丢弃旧帧，严禁无界队列或三缓冲堆积。
2. **USB 采集线程零阻塞**：
   USB 异步采集/回调线程严禁 `malloc`、持重锁或调用 ArkTS NAPI，仅向无锁 SPSC `RingBuffer` 写入数据。
3. **禁止写死设备型号**：
   禁止硬编码 MS2130 的 VID/PID 或端点号，必须通过 `uvc-core` 动态解析 USB 描述符。
4. **生命周期幂等释放**：
   页面退后台、销毁或 USB 拔出时，必须幂等停止所有线程并安全释放 `OHNativeWindow`、`EGLContext`、`OH_AudioRenderer` 与文件描述符。
5. **保持 `uvc-core` 纯净**：
   `packages/uvc-core` 的 C++ 基线严禁引入任何鸿蒙 NDK、libusb 或系统特定头文件，保持纯 C++17。
6. **先验证再声明**：
   未经实际验证，不得声称构建、测试、设备能力、API 或集成可用；请在 PR 描述中如实报告执行的命令与结果。
