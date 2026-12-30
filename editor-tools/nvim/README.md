# nvim

基于 **[LazyVim](https://www.lazyvim.org/)** 的个人 Neovim 编辑器配置模块（以 `git subtree` 关联 `MyLazyVim` 仓库），用于终端内的现代代码编辑、AI 辅助编程与 Markdown 写作。

## 作用与特性

- **LazyVim 基础架构**：通过 `lazy.nvim` 管理插件与锁定版本（`lazy-lock.json`），开箱提供 LSP、Treesitter、模糊搜索与快捷键引导。
- **自定义插件扩展**（`lua/plugins/`）：
  - AI 与补全：`avante.lua`、`blink.cmp.lua`、`luasnip.lua`；
  - 文档与视觉：`colorschema.lua`、`render-markdown.lua`、`markdown-preview.lua`、`image.lua`；
  - 专项工作流：`leetcode.lua`、`love2d.lua`、`cmd.lua`。

## 文件说明

| 路径 | 说明 |
| :--- | :--- |
| `init.lua` | Neovim 启动入口，引导 LazyVim 配置 |
| `lua/config/` | 核心选项、快捷键与自动命令配置 |
| `lua/plugins/` | 自定义插件配置与覆盖 |
| `lazy-lock.json` / `lazyvim.json` | 插件版本锁与 LazyVim Extras 启用清单 |

## 部署与同步

- 部署目标：`editor-tools/nvim/` → `~/.config/nvim`（目录 symlink）。
- 子仓库同步使用 `./scripts/subtree.sh pull nvim` / `push nvim`。
