# doom

Doom Emacs 个人编辑器配置模块（本仓库默认启用的 Emacs 方案，以 `git subtree` 关联 `MyEmacs` 的 `doom` 分支），提供模块化开发、LSP、Markdown 与 Org-mode 知识管理工作流。

## 作用与特性

- **外观与基础**：使用 `JetBrainsMono Nerd Font`（`12.0pt`）与 `doom-gruvbox` 主题，默认开启行号显示；在 `daemon` 模式下自动从登录 Shell 同步 `PATH` 与 `exec-path`。
- **模块化配置**（`lisp/`）：按领域拆分界面（`config-ui`）、编辑体验（`config-editor`）、终端（`config-term`）、LSP 代码补全与诊断（`config-lsp`）、Markdown（`config-markdown`）、Org 笔记与 Roam（`config-org`）、Hugo 博客导出（`config-org-hugo`）以及日历集成（`config-org-calendar`）。
- **自定义代码片段与脚本**：内置 `snippets/` 模板与 `scripts/` 辅助脚本。

## 文件说明

| 路径 | 说明 |
| :--- | :--- |
| `init.el` | Doom 模块开关声明 |
| `config.el` | 主配置入口、字体/主题、Daemon PATH 同步与子模块加载 |
| `packages.el` | 额外第三方 Emacs 包声明 |
| `lisp/` | 按功能拆分的 Elisp 配置模块及 `org/` 子模块 |
| `snippets/` / `scripts/` | Yasnippet 代码片段与辅助脚本 |

## 部署与同步

- 部署目标：`editor-tools/doom/` → `~/.config/doom`（目录 symlink，在 `chezmoi` 中设置 `emacs = "doom"` 时启用，与原生 `emacs` 模块互斥）。
- 修改 `init.el` 或 `packages.el` 后需运行 `doom sync`；子仓库同步使用 `./scripts/subtree.sh pull doom` / `push doom`。
