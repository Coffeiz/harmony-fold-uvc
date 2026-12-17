---
name: release
description: PR 准备、CI 审核与发布证据
---

# PR 准备、CI 审核与发布证据

按[同步指南](../../docs/development/README.md)核对远端。仅向 `Coffeiz/harmony-fold-uvc` 的功能分支推送。提交推送授权不包含开 PR。

获准开 PR 后显式指定 `--repo Natsuho-1947/harmony-fold-uvc --base main --head Coffeiz:<功能分支>`，默认创建草稿。核对返回的目标仓库、分支及 head SHA。Fork 快速检查只用于预检，合并前核对上游 PR 最新版本对应的完整验收与氖猫审核。若上游需要批准运行工作流，标记待批准。

上游统一管理版本、标签和正式发布。确认合并后同步 Fork 和本地 main，核对上游实际合并 SHA，禁止用功能分支覆盖 main。

分开治理、设备实验与模块替换。PR 双语说明范围、测试、缺口、回退与审核人。按该 SHA 核对 CI，说明缺失的真机证据。

密钥、签名配置、设备标识和原始采集内容不得进入 Git 与日志。提交、推送、开 PR 或发布前取得明确授权。遵守 [AGENTS](../../AGENTS.md) 的审核规则。
