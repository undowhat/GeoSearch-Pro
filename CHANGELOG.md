# 更新日志（Changelog）

本项目遵循清晰的里程碑演进记录。

## [0.8.2] - 2026-12-26

### 新增
- 新增 **「关于」** 界面（位于「设置 → 关于」及系统托盘菜单），展示客户端与引擎 ABI 版本、GitHub 开源仓库入口与复制链接按钮，以及内嵌微信赞赏码（深色模式下保持高对比度白底）。
- 重构源码目录结构为 `src/app/`、`src/core/`、`src/ui/`、`src/views/` 与独立单元测试 `tests/`。
- 新增 `gs_native_core` 纯逻辑静态库及 `GeoSearchNativeTests` 单元测试套件。
- 升级并绑定封装版 **Geo Search SDK 0.8.2**。
- 完善开源仓库文档：`README.md`、`LICENSE`（MIT）、`CONTRIBUTING.md`、`CHANGELOG.md` 及 GitHub Issue/PR 模板。

### 优化
- 通过 WIC 懒加载并按 DPI 进行 `Fant` 缩放渲染内嵌 PNG 与应用图标，避免启动开销并在设备丢失/DPI 切换时安全重建。
- 通过 `WS_CLIPCHILDREN` 与渲染缓存优化高刷新场景下的输入与绘制体验。
- 完善 `scripts/package.ps1` 与 `installer/GeoSearchNative_Setup.iss` 打包配置至 `v0.8.2`。

## [0.8.1]

### 修复与优化
- 升级至 SDK 0.8.1，使用统一扫描接口。
- 添加 `WS_CLIPCHILDREN` 消除搜索框闪烁。

## [0.8.0]

### 新增
- 升级至 SDK 0.8.0，支持确定性构建进度展示与任务取消。
- 新增 Inno Setup 6 安装包脚本与便携版 ZIP 打包脚本。

## 早期里程碑

- **M4**：6 大资产透镜、几何子筛选、Fluent 排序菜单、搜索建议条、匹配解释抽屉、仪表盘下钻浏览与最近搜索历史。
- **M3**：进度横幅、变更提示 Toast、拖放添加数据源、多源管理、5 标签设置中心与 INI 配置持久化。
- **M2**：关键词高亮、详情抽屉、`FluentPopupMenu`、系统托盘图标与 `QuickHudWindow`（`Ctrl+Shift+F`）。
- **M1**：首个 Win32 + Direct2D / DirectWrite 原生客户端 MVP（基于 SDK 0.7.0）。
