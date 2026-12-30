# fuzzel

轻量、极速的原生 Wayland 应用启动器与 dmenu 菜单模块，用于快捷键快速启动应用（Niri `Mod+D`、Hyprland `Super+R`）以及状态栏脚本菜单（如 USB 弹出菜单）。

## 作用与特性

- **极速原生启动**：无 XWayland 依赖，适合高频快捷键唤起与脚本交互式 dmenu 选择。
- **昼夜主题联动**：与 `~/.local/state/waybar/fuzzel-theme.ini` 联动，自动跟随状态栏日/夜主题切换配色。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `fuzzel.ini` | Fuzzel 字体、布局尺寸、图标与主题引用配置 |

## 部署目标

- `fuzzel.ini` → `~/.config/fuzzel/fuzzel.ini`（symlink）
- 初始主题状态 → `~/.local/state/waybar/fuzzel-theme.ini`（chezmoi `create_` 首次写入）

## 常用命令

```bash
# 直接打开应用启动器
fuzzel

# dmenu 模式供脚本调用
printf "Option A\nOption B\n" | fuzzel --dmenu
```
