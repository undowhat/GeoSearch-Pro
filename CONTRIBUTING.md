# 参与贡献（Contributing）

感谢你对 **Geo Search (GeoSearch Pro)** 的关注！欢迎通过 Issue、讨论与 Pull Request 共同完善这个项目。

## 1. 开发环境准备

- Windows 10 / 11（x64）
- Visual Studio 2022 / 2026（MSVC，支持 C++20）
- CMake ≥ 3.20 与 Ninja
- 本地已安装的 **Geo Search SDK `0.8.2`**

> 本仓库不包含封闭的 SDK 二进制文件。配置 CMake 时请通过 `-DGEOSEARCH_SDK_DIR="<你的 SDK 路径>"` 指向本地 SDK。

## 2. 本地构建与测试

请在 **x64 Native Tools Command Prompt for VS** 中运行：

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGEOSEARCH_SDK_DIR="E:/Geo/Geo Search SDK/0.8.2"
cmake --build build
ctest --test-dir build --output-on-failure
```

提交 Pull Request 前，请确保：

1. Release 构建 **零错误、零新增警告**（项目启用 `/W4`）。
2. `ctest --test-dir build --output-on-failure` 全部通过。
3. 涉及 UI 改动时，已在浅色/深色主题及不同 DPI 下检查布局与文字裁切。

## 3. 代码组织与风格

- `src/app/`：程序入口、崩溃处理、格式化器与 INI 配置持久化（纯逻辑请尽量放入 `gs_native_core` 以便单测）。
- `src/core/`：后台线程与 C ABI 封装，避免在 UI 线程执行阻塞磁盘/引擎操作。
- `src/ui/`：Direct2D 上下文、主题令牌与可复用绘制原语。
- `src/views/`：主窗口及视图渲染逻辑。
- `tests/`：单元与回归测试。
- 文件编码统一使用 **UTF-8**，缩进使用 **4 个空格**（详情见 `.editorconfig`）。

## 4. 提交信息约定

建议沿用简洁的 Conventional Commits 风格：

- `feat(scope): ...` — 新功能
- `fix(scope): ...` — 问题修复
- `perf(scope): ...` — 性能优化
- `refactor(scope): ...` — 代码重构
- `docs: ...` — 文档更新
- `chore: ...` — 构建、脚本或仓库维护

## 5. 提交 Pull Request

- 尽量保持单个 PR 聚焦于一个明确问题或功能，便于审阅。
- 在描述中说明改动背景、实现方式与测试结果（若包含界面变动，建议附上截图）。
- 请勿提交本地构建产物（`build/`、`dist/`）、个人配置文件或 SDK 二进制文件。
