# lazygit

终端交互式 Git TUI 工具配置模块，用于在命令行中高效完成暂存、提交、分支管理、Rebase 与冲突处理。

## 作用与特性

- **Nerd Font v3 图标**：启用 `gui.nerdFontsVersion: "3"`，与终端的 JetBrainsMono Nerd Font 保持图标一致。
- **GPG 签名兼容**：保留 `git.overrideGpg: false`，尊重 Git 全局/仓库级签名配置。
- **目录联动**：配合 `zsh` 模块中定义的 `lg` 函数，可在退出 Lazygit 时自动切换到选中的仓库目录。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `config.yml` | Lazygit 界面与 Git 行为配置 |

## 部署目标

- `config.yml` → `~/.config/lazygit/config.yml`（symlink）
