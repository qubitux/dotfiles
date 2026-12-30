# kitty

GPU 加速的现代化终端模拟器配置模块，当前作为 Linux Wayland 桌面环境（Niri / Hyprland）的默认终端使用。

## 作用与特性

- **字体与配色**：采用 `JetBrainsMono Nerd Font`（`12.0pt`）搭配内置 `Gruvbox Dark Soft` 配色方案。
- **窗口与视觉**：`8px` 内边距、背景不透明度 `0.90`、关闭提示音、启用闪烁竖线光标（`beam`）与顶部斜切 Powerline 风格标签栏。
- **常用快捷键**：`Ctrl+Shift+T/W` 新建与关闭标签页，`Ctrl+Shift+Left/Right` 切换标签页，`Ctrl+Shift+Up/Down` 逐行滚动。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `kitty.conf` | Kitty 主配置（字体、透明度、标签栏与快捷键） |
| `Gruvbox Dark Soft.conf` | Gruvbox Dark Soft 终端配色文件（由 `kitty.conf` 引入） |

## 部署目标

- `kitty.conf` → `~/.config/kitty/kitty.conf`（symlink）
- `Gruvbox Dark Soft.conf` → `~/.config/kitty/Gruvbox Dark Soft.conf`（symlink）

## 常用命令

```bash
# 热重载配置（或在 Kitty 窗口中按 Ctrl+Shift+F5）
kill -SIGUSR1 $(pidof kitty)
```
