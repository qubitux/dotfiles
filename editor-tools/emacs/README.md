# emacs

原生 GNU Emacs 个人配置模块（以 `git subtree` 关联 `MyEmacs` 的 `main` 分支，与 `editor-tools/doom` 互斥），用于不依赖 Doom 框架的轻量原生 Emacs 环境。

## 作用与特性

- **模块化 Elisp 架构**：通过 `init.el` 按需加载 `lisp/` 下的编辑器、主题、LSP、Org-mode、Markdown、LaTeX、Magit 与终端（`init-ghost`）模块。
- **内置编辑与知识管理生态**：集成 Evil Vim 键位、Gruvbox / Doom 主题、Company / Consult / LSP-UI、Org-modern / Org-roam-ui / Ox-hugo 与自定义 `snippets/` 片段。
- **Daemon 与 GUI 适配**：区分 `daemon` 与独立启动模式，在创建图形 Frame 后按需加载 GUI 专属组件。

## 文件说明

| 路径 | 说明 |
| :--- | :--- |
| `init.el` | 原生 Emacs 入口配置、包源（MELPA）、光标/高亮样式与模块加载 |
| `lisp/` | 拆分后的功能配置模块（`init-editor`、`init-theme`、`init-lsp`、`init-org`、`init-markdown` 等） |
| `snippets/` | 自定义代码片段目录 |

## 部署与同步

- 部署目标：`init.el`、`lisp/`、`snippets/` → `~/.emacs.d/*`（symlink，需在 `chezmoi` 中设置 `emacs = "emacs"` 启用）。
- 子仓库同步使用 `./scripts/subtree.sh pull emacs` / `push emacs`。
