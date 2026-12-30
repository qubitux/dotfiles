# swaylock

Wayland 屏幕锁定模块，用于手动锁屏或在空闲/休眠前锁定桌面会话。

## 作用与特性

- **统一视觉风格**：采用 Catppuccin Mocha 深色配色（背景 `#1e1e2e`、圆环 `#89b4fa`、验证绿 `#a6e3a1`、错误红 `#f38ba8`），与 Waybar / Quickshell 风格一致。
- **交互细节**：使用 `JetBrainsMono Nerd Font` 字体，启用失败次数提示（`show-failed-attempts`）并忽略空密码误触（`ignore-empty-password`）。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `config` | 锁屏背景色、圆环指示器尺寸与状态配色配置 |

## 部署目标

- `config` → `~/.config/swaylock/config`（symlink）

## 常用命令

```bash
# 立即锁屏（后台运行，常用于快捷键与 swayidle）
swaylock -f
```
