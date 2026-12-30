# rofi

Wayland 原生应用程序启动器配置模块（基于 Rofi v2.1+），内置 Lua 5.4 左侧分类菜单引擎，并与状态栏昼夜主题自动联动。

## 作用与特性

- **分类应用启动器**：通过 `scripts/` 中的 Lua 分类脚本扫描桌面应用，提供左侧分类导航栏与快速搜索过滤。
- **昼夜主题同步**：引入 `~/.local/state/waybar/rofi-theme.rasi`，随 `waybar/scripts/theme.sh` 自动在 Catppuccin 日/夜配色间切换。
- **状态栏集成**：点击 Waybar 或 Quickshell 左上角应用图标时调用 `~/.config/waybar/scripts/launcher.sh` 启动分类模式。

## 文件说明

| 路径 | 说明 |
| :--- | :--- |
| `config.rasi` | Rofi 基础行为、字体与通用主题配置 |
| `launcher.rasi` | 分类应用启动器专用布局样式 |
| `scripts/` | Lua 5.4 应用分类扫描与菜单驱动脚本 |

## 部署目标

- `config.rasi`、`launcher.rasi`、`scripts/` → `~/.config/rofi/*`（symlink）
- 初始主题状态 → `~/.local/state/waybar/rofi-theme.rasi`（chezmoi `create_` 首次写入）

## 依赖与用法

- 依赖 `rofi` 与 `lua54`（可选安装 `lua54-filesystem` 开启零子进程扫描加速）。
- 分类模式启动：`~/.config/waybar/scripts/launcher.sh`；基础模式：`rofi -show drun`。
