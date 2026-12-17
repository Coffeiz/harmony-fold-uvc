# 文档导航

[English](README.en.md)

项目已重启，主线包含 C++ 包、着色器和诊断 CLI。应用位于 `feat/fold-uvc-monitor-app`。Rust 工作区已有主机骨架，两条 P0 真机验证仍待完成。

| 问题 | 入口 |
| --- | --- |
| 用户体验 | [PRD 001](prds/PRD-001-fold-monitor.md) · [规范](prds/README.md) |
| 选型理由 | [ADR 0001](adr/0001-rust-engine.md) · [规范](adr/README.md) |
| 模块归属 | [Monorepo](architecture/README.md) · [开发](development/README.md) |
| 如何验收 | [P0](testing/p0.md) · [主机与差异测试](testing/README.md) |
| 历史证据 | [报告](reports/README.md) · [真机记录](reports/device-history.md) |
| 如何协作 | [PR 规范](ops/release.md) · [AGENTS](../AGENTS.md) · [CI](../.github/workflows/ci.yml) |

保留[初版规格](harmony-uvc-monitor-spec.md)与[协议笔记](uvc-protocol-notes.md)原路径，兼容已有链接。重启决策查 ADR，实测行为查报告。

## 文档目录树

```text
docs/
├── adr/                         # 架构决策
├── architecture/                # 模块边界
├── development/                 # 开发与构建
├── ops/                         # PR 与发布
├── prds/                        # 产品需求
├── reports/                     # 历史记录与实测
├── testing/                     # 回归与验收
├── harmony-uvc-monitor-spec.md
└── uvc-protocol-notes.md
```
