# zsh

跨发行版通用 Zsh Shell 环境模块，整合 **Sheldon** 声明式插件管理与 **Starship** 提示符，提供高速启动、补全、历史建议与语法高亮。

## 作用与特性

- **环境与历史**：去重维护 `PATH`（自动加入 `~/.local/bin` 与 `~/.config/emacs/bin`），兼容 NixOS/Home Manager 会话变量，启用 `10000` 条跨会话共享历史（`SHARE_HISTORY`、`HIST_IGNORE_DUPS`、`HIST_IGNORE_SPACE`）与 Emacs 行编辑键位。
- **Sheldon 插件栈**（`sheldon.toml`）：声明式管理 `zsh-completions`、`compinit`、`zsh-autosuggestions` 与 `zsh-syntax-highlighting`，无需臃肿的 Oh-My-Zsh 框架。
- **Starship 提示符**（`starship.toml`）：展示 Git 分支与状态、Nix Shell、Python/Node/Rust/Go/C/Lua 工具链版本与耗时；在 SSH 会话中自动切换为带醒目主机标识的 `ssh` profile。
- **工具集成与本机扩展**：自动初始化 `fnm`（切换目录自动切换 Node 版本），内置 `lg` 函数支持退出 Lazygit 后同步切换目录，并加载未纳入仓库的 `~/.zshrc.local`。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `zshrc` | Zsh 主启动脚本 |
| `sheldon.toml` | Sheldon 声明式 Zsh 插件清单 |
| `starship.toml` | Starship 提示符样式与 SSH profile 配置 |

## 部署目标

- `zshrc` → `~/.zshrc`（symlink）
- `sheldon.toml` → `~/.config/sheldon/plugins.toml`（symlink）
- `starship.toml` → `~/.config/starship.toml`（symlink）

## 常用命令

```bash
# 更新 Sheldon 管理的全部 Zsh 插件
sheldon lock --update

# 重载当前 Shell 配置
source ~/.zshrc
```
