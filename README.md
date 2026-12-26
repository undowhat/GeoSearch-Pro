<div align="center">

# Geo Search (GeoSearch Pro)

**纯原生、轻量、瞬时响应的 Windows 本地 GIS 数据桌面检索客户端**

基于 Win32 + Direct2D / DirectWrite 构建，零第三方 UI 框架依赖，面向 FileGDB、PersonalGDB、Shapefile 与工程文档提供毫秒级检索体验。

[![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11%20x64-0078D6?logo=windows&logoColor=white)](https://github.com/undowhat/GeoSearch-Pro)
[![Language](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)](https://github.com/undowhat/GeoSearch-Pro)
[![UI](https://img.shields.io/badge/UI-Win32%20%2B%20Direct2D-0F7B6C)](https://github.com/undowhat/GeoSearch-Pro)
[![Version](https://img.shields.io/badge/Version-v0.8.2-4C1)](./CHANGELOG.md)
[![License](https://img.shields.io/badge/License-MIT-blue.svg)](./LICENSE)

[核心特性](#-核心特性) · [支持格式与边界](#-支持格式与边界) · [快捷键](#-快捷键一览) · [架构与目录](#-架构与目录结构) · [从源码构建](#-从源码构建) · [赞赏支持](#-赞赏支持)

</div>

---

## 📖 项目简介

日常测绘、国土与 GIS 项目中，数据往往散落在海量文件夹、`.gdb`、`.mdb` 和 `.shp` 中。打开 ArcGIS / QGIS 逐层查找既慢又笨重，而常规桌面搜索工具往往无法感知 GIS 容器内部的要素类与数据集别名。

**Geo Search** 是一个专为 Windows 桌面打造的原生 GIS 资产检索客户端：

- **纯原生高性能**：基于 Win32 与 Direct2D / DirectWrite 自绘 Fluent 2 界面，无 Electron / Chromium / Qt 等重型运行时，体积小、冷启动快、高 DPI（Per-Monitor DPI v2）下清晰锐利。
- **异步无阻塞架构**：UI 线程仅读取不可变快照，所有索引构建、搜索、元数据查询、校验修复与 USN 监听均在后台线程通过纯 C ABI 调用 `geosearch.dll`。
- **深度 GIS 语义**：原生理解容器、矢量图层（点/线/面）、属性表以及数据集别名，同时兼顾普通工程、影像、文档与脚本文件检索。
- **只读与安全**：严格以只读方式扫描源 GIS 目录和容器目录表，绝不修改任何原始数据。

---

## ✨ 核心特性

- **瞬时检索与智能增强**
  - 子串即时匹配（ASCII 不区分大小写，UTF-8 中文精确匹配）与关键词高亮。
  - 可自由开关的智能搜索能力：领域词典同义词扩展（例如 `图斑 ↔ DLTB`）、中文拼音检索（全拼/首字母）、带预算的拼写容错与模糊恢复。
  - 搜索建议条与 Shapefile 伴随文件（`.dbf` / `.shx` / `.prj` 等）显示开关。
- **多维度资产透镜与几何筛选**
  - 6 大资产透镜：`全部`、`矢量图层`、`GIS 容器`、`工程/影像`、`文档/表格`、`脚本/其他`。
  - 几何子筛选：`全部几何`、`面 (Polygon)`、`线 (Polyline)`、`点 (Point)`、`属性表 (Table)`。
  - 支持按相关度、名称、大小、修改时间排序，以及列头快速切换排序。
- **仪表盘下钻与详情抽屉**
  - 空查询时展示索引概览仪表盘，支持点击卡片直接下钻浏览容器与数据集。
  - 选中任意结果可展开右侧详情抽屉，查看路径、大小、时间、空间参考/要素统计（视数据可用性而定）及匹配解释，支持一键打开、定位与复制路径。
- **全局快速搜索 HUD 与系统托盘**
  - 独立轻量的悬浮搜索窗（默认全局快捷键 `Ctrl+Shift+F`，可在设置中切换为 `Alt+Space`），并实时检测快捷键冲突。
  - 支持关闭最小化到系统托盘、开机自启与单实例保护。
- **多源管理、实时监听与维护诊断**
  - 支持拖拽文件夹、`.gdb`、`.shp` 或 `.mdb` 直接加入索引源。
  - 内置 USN 实时文件系统监听，自动捕捉新增、重命名与删除变更。
  - 提供增量更新、压缩优化、完整性校验（双 Superblock / Manifest / CRC32c）、离线修复及可一键复制的诊断报告。
  - 支持浅色、深色与跟随系统主题，自动记忆窗口位置尺寸与最近 20 条去重搜索历史。

---

## 🗂 支持格式与边界

Geo Search 客户端严格消费封装好的 **Geo Search SDK (`0.8.2`)**，底层针对 Windows 桌面常见 GIS 容器采用纯原生零运行时读取器：

| 格式 | 类型 | 元数据读取方式 | 说明 |
| --- | --- | --- | --- |
| **ESRI Shapefile (`.shp`)** | 单文件数据集 | 文件名推导 | 0 字节磁盘 I/O，不解析 `.dbf` 与几何体 |
| **ESRI File Geodatabase (`.gdb`)** | 目录容器 | 仅读取 `a00000004.gdbtablx` / `a00000004.gdbtable` | 提取要素类名称与数据集级别名，严格过滤字段级别名，不打开要素数据表 |
| **ESRI Personal Geodatabase (`.mdb`)** | 单文件数据库 | Jet 3 / Jet 4 目录页扫描 | 兼容现代（`GDB_Items`）与旧版（`GDB_FeatureClasses`）Schema，自动识别并排除非 GIS Access 数据库 |
| **常规文件与文件夹** | 文件系统资产 | 文件路径与基础属性 | 覆盖工程、影像、文档、表格、脚本等常见办公与 GIS 配套文件 |

### 明确的非目标（Boundaries）

为了保持毫秒级检索速度、极低磁盘 I/O 和数据安全，本工具 **不会**：

- 解码矢量几何坐标、要素属性行或 DBF 表内容；
- 修改任何源 GIS 数据（严格只读访问）；
- 解码栅格像素、影像金字塔或 TIN；
- 连接企业级/网络数据库（如 SDE、Oracle、PostgreSQL/PostGIS）或网络 UNC 共享盘。

---

## ⌨️ 快捷键一览

| 快捷键 | 作用域 | 功能 |
| --- | --- | --- |
| `Ctrl+Shift+F` / `Alt+Space` | 全局 | 唤起 / 隐藏快速搜索 HUD（可在设置中切换） |
| `Ctrl+F` | 主窗口 | 聚焦并全选搜索输入框 |
| `Ctrl+,` | 主窗口 | 打开设置与数据源界面 |
| `F5` | 主窗口 | 触发索引增量更新 |
| `Enter` / 双击 | 结果列表 | 打开选中项（图层默认在资源管理器中定位） |
| `Ctrl+Enter` | 结果列表 | 在资源管理器中定位选中项 |
| `Ctrl+C` | 结果列表 | 复制选中项完整路径（输入框无选区时） |
| `↑` / `↓` / `PgUp` / `PgDn` / `Home` / `End` | 结果列表 | 快速移动选中行 |
| `Alt+↓` | 搜索框 | 展开 / 收起搜索历史弹窗 |
| `Alt+←` | 主窗口 | 退出分类浏览模式 |
| `Esc` | 主窗口 | 逐级关闭详情抽屉 / 退出分类浏览 / 清空搜索词 / 返回搜索页 |

---

## 🏗 架构与目录结构

```text
GeoSearch-Pro/
├── CMakeLists.txt                # CMake 构建脚本（严格消费外部 Geo Search SDK 0.8.2）
├── docs/
│   └── 赞赏码.png                 # 内嵌到“关于”界面的赞赏码源图
├── installer/
│   └── GeoSearchNative_Setup.iss # Inno Setup 6 安装包脚本
├── scripts/
│   └── package.ps1               # 便携版 ZIP 与安装包一键打包脚本
├── src/
│   ├── app/                      # 入口、崩溃处理、格式化器、INI 配置持久化
│   │   ├── main.cpp
│   │   ├── CrashHandler.{h,cpp}
│   │   ├── Formatters.{h,cpp}
│   │   └── AppSettings.{h,cpp}
│   ├── core/                     # 后台工作线程与纯 C ABI 封装（零 UI 依赖）
│   │   └── CoreHost.{h,cpp}
│   ├── ui/                       # Direct2D 上下文、WIC 解码、设计令牌与通用组件
│   │   ├── D2DContext.{h,cpp}
│   │   ├── ThemeTokens.h
│   │   ├── UiPrimitives.{h,cpp}
│   │   ├── FluentPopupMenu.{h,cpp}
│   │   ├── SearchHistoryPopup.{h,cpp}
│   │   └── QuickHudWindow.{h,cpp}
│   ├── views/                    # 主窗口与各视图模块
│   │   ├── AppState.h
│   │   ├── MainWindow.{h,cpp}
│   │   ├── DashboardView.{h,cpp}
│   │   ├── ResultsView.{h,cpp}
│   │   └── SettingsView.{h,cpp}  # 含：索引源、维护、搜索、常规、诊断、关于
│   ├── App.ico
│   ├── app.manifest
│   ├── app.rc
│   └── resource.h
└── tests/
    └── GeoSearchNativeTests.cpp  # 纯逻辑单元测试（格式化、高亮、筛选、配置读写）
```

### 核心设计要点

- **逻辑与 UI 解耦**：`gs_native_core` 静态库封装纯逻辑（格式化、分词高亮、透镜/几何筛选、INI 持久化），可直接进行无 UI 单元测试。
- **零锁快照渲染**：后台搜索与浏览构建生成不可变 `std::shared_ptr<const ResultSnapshot>`，UI 线程按原子读取进行 Direct2D 绘制，并结合 `TextLayoutCache` 缓存文本布局。
- **资源自包含**：`src/app.rc` 将应用图标与 `docs/赞赏码.png` 直接嵌入可执行文件，发布时只需携带 `GeoSearchNative.exe` 与 `geosearch.dll`。

---

## 🛠 从源码构建

### 环境要求

- **操作系统**：Windows 10 / 11（x64）
- **编译器**：Visual Studio 2022 / 2026（含「使用 C++ 的桌面开发」，支持 C++20）
- **构建工具**：CMake ≥ 3.20、Ninja
- **外部依赖**：已封装的 **Geo Search SDK `0.8.2`**（包含 `include/geosearch/geosearch.h`、`lib/cmake/GeoSearch`、`bin/geosearch.dll`）
  > 本仓库 **不包含** 封闭的 `Geo Search SDK` 二进制文件。请先在本地准备好对应版本的 SDK，并通过 `-DGEOSEARCH_SDK_DIR` 指定路径。
- **可选工具**：Inno Setup 6（仅用于生成 `.exe` 安装包）

### 编译与测试

在 **x64 Native Tools Command Prompt for VS** 中执行：

```powershell
# 1. 配置项目（如 SDK 不在默认路径 E:/Geo/Geo Search SDK/0.8.2，请替换为你的实际路径）
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGEOSEARCH_SDK_DIR="E:/Geo/Geo Search SDK/0.8.2"

# 2. 编译（构建完成后会自动将 geosearch.dll 复制到输出目录）
cmake --build build

# 3. 运行单元测试
ctest --test-dir build --output-on-failure
```

### 打包便携版与安装包

```powershell
.\scripts\package.ps1
```

脚本会在 `dist/` 下生成便携版目录、`GeoSearchNative_v0.8.2_x64_portable.zip`，若检测到 Inno Setup 6（`ISCC.exe`）还会同时生成安装程序 `GeoSearchNative_Setup_v0.8.2_x64.exe`。

---

## ⚙️ 命令行参数与本地数据

- **指定索引文件路径**：

  ```powershell
  GeoSearchNative.exe --index "D:\MyData\custom.gix"
  ```

- **默认索引目录**：`%LOCALAPPDATA%\GeoSearch\index.gix`
- **配置文件**：保存在用户本地配置目录的 INI 文件中（可通过客户端「设置 → 诊断信息」查看当前运行状态与路径）

---

## 🤝 参与贡献

欢迎提交 Issue、建议或 Pull Request！在参与前请先阅读 [CONTRIBUTING.md](./CONTRIBUTING.md)。

- 报告问题：[Bug 报告](https://github.com/undowhat/GeoSearch-Pro/issues/new?template=bug_report.yml)
- 提出想法：[功能建议](https://github.com/undowhat/GeoSearch-Pro/issues/new?template=feature_request.yml)
- 版本历史：[CHANGELOG.md](./CHANGELOG.md)

---

## 📄 开源协议

本项目基于 [MIT License](./LICENSE) 开源。

---

## ☕ 赞赏支持

如果 **Geo Search** 帮你节省了查找数据的时间、提升了日常工作效率，欢迎通过微信扫码赞赏支持作者持续维护与打磨：

<div align="center">
  <img src="./docs/赞赏码.png" alt="Sonder 的赞赏码" width="220" />
</div>

<div align="center">
  <sub>感谢每一份 Star、反馈与支持！</sub>
</div>
