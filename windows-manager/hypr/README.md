# hypr

Hyprland 动态平铺 Wayland 窗口管理器配置模块，负责桌面布局、窗口圆角与毛玻璃特效、动画、快捷键、输入法环境变量以及会话自启动。

## 作用与特性

- **双版本配置支持**：
  - `hyprland.lua`：面向 **Hyprland v0.57+** 原生 Lua 配置引擎（当前主配置）；
  - `hyprland.conf`：保留旧版 hyprlang 语法，用于尚未升级至 0.57 的机器兼容。
- **默认生态组合**：终端 `kitty`、文件管理器 `dolphin`、启动器 `fuzzel`、状态栏 `quickshell`、输入法 `fcitx5`。
- **会话自启动与层规则**：通过 `hl.on("hyprland.start", ...)` 自动启动 `fcitx5 -d --replace` 与 `quickshell`，并为 `quickshell-bar` 图层配置毛玻璃模糊（`blur` / `blur_popups` / `ignore_alpha`）。
- **核心快捷键**（`$mainMod = SUPER`）：
  - `Super+Q` 终端 / `Super+R` `fuzzel` 启动器 / `Super+E` `dolphin` / `Super+C` 关闭窗口 / `Super+V` 浮动切换 / `Super+1~0` 切换工作区。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `hyprland.lua` | Hyprland v0.57+ Lua 主配置 |
| `hyprland.conf` | Hyprland v0.53~0.56 兼容配置 |

## 部署目标

- `hyprland.lua` → `~/.config/hypr/hyprland.lua`（symlink）
- `hyprland.conf` → `~/.config/hypr/hyprland.conf`（symlink）

## 常用命令

```bash
# 校验 Lua 配置语法
Hyprland --verify-config -c ~/.config/hypr/hyprland.lua

# 热重载配置并查看错误
hyprctl reload && hyprctl configerrors
```
