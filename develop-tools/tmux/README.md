# tmux

终端复用器配置模块，用于会话持久化、多窗口/多面板分屏协作以及远程 SSH 断线恢复。

## 作用与特性

- **现代终端与图形协议支持**：启用 `tmux-256color` 真彩、鼠标支持、低延迟 `escape-time 10`、`50000` 行滚动历史，并开启 `allow-passthrough on` 以透传 Kitty Graphics Protocol 等终端图像协议。
- **直观快捷键**（前缀键改为 `Ctrl+a`）：
  - `Prefix + |` / `Prefix + -` 水平/垂直分屏，保留当前目录；`Prefix + c` 在当前目录新建窗口；
  - `Prefix + h/j/k/l` Vim 风格切换面板，`Prefix + H/J/K/L` 连续调整面板尺寸；
  - `Prefix + r` 热重载配置；复制模式启用 `vi` 键位（`v` 选择、`y` 复制）。
- **状态栏与会话恢复**：Catppuccin Mocha 配色底部状态栏；集成可选 TPM 插件（`tmux-sensible`、`tmux-resurrect`、`tmux-continuum` 自动恢复会话）。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `tmux.conf` | Tmux 完整配置（终端兼容、键位、状态栏与 TPM 插件声明） |

## 部署目标

- `tmux.conf` → `~/.config/tmux/tmux.conf`（symlink）

## 常用命令

```bash
# 首次安装 TPM 插件（在 tmux 会话中按 Ctrl+a 再按 I）
git clone https://github.com/tmux-plugins/tpm ~/.tmux/plugins/tpm
```
