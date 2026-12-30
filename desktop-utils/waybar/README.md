# waybar

Wayland 顶栏状态栏与配套桌面生态模块，当前主要服务于 **Niri** 合成器，提供琉璃昼夜主题、原生 C11 扩展面板以及 Rofi / Fuzzel 启动器联动。

## 作用与特性

- **三段式顶栏**：左侧集成应用启动器、Niri 工作区与窗口任务栏（含溢出下拉面板）、MPRIS 媒体播放；中间为时钟与农历日历/媒体弹窗；右侧为系统托盘（含拖拽置顶与溢出面板）、背光、USB、网络、内存、音频、昼夜主题切换与电池/电源菜单。
- **原生 C11 辅助工具**（`src/`）：编译安装至 `~/.local/bin/`，包括：
  - `waybar-calendar-panel`：GTK3 农历日历与媒体控制弹窗；
  - `waybar-tray-panel`：StatusNotifierWatcher 代理与可拖拽排序/置顶的托盘溢出面板；
  - `waybar-workspaces-panel`：Niri 工作区事件代理与拖拽移动窗口的溢出面板；
  - `waybar-autohide`：顶边 2px 悬停触发的自动隐藏守护进程。
- **昼夜双主题同步**：`scripts/theme.sh` 与 `waybar-theme.timer` 联动 `gammastep`，同步切换 Waybar、Rofi、Fuzzel 与 Quickshell 的日/夜主题。

## 文件说明

| 路径 | 说明 |
| :--- | :--- |
| `config` / `config-autohide.json` | 常驻模式与自动隐藏模式 Waybar 配置 |
| `style.css` / `themes/` | 顶栏玻璃拟态样式与 Catppuccin 日/夜主题变量 |
| `menus/` | 右键空白菜单、时钟菜单、电源菜单（GTK XML） |
| `scripts/` | 启动器、自动隐藏、主题同步、MPRIS、USB 等脚本 |
| `src/` | C11 辅助程序源码与 `Makefile` |
| `services/` | `systemd --user` 辅助服务（Niri 专用服务通过 `ConditionEnvironment=NIRI_SOCKET` 隔离）及 `10-local-bin.conf` |
| `rofi/` / `fuzzel/` | 配套应用启动器配置（详见各自 `README.md`） |
| `calendar/` / `tray/` / `workspaces/` | C11 面板的独立配置与样式资源 |

## 部署目标

- `config`、`config-autohide.json`、`style.css`、`menus/`、`scripts/`、`themes/`、`calendar/`、`tray/`、`workspaces/` → `~/.config/waybar/*`（symlink）
- `services/*.{service,timer}` → `~/.config/systemd/user/*`（symlink）
- `services/10-local-bin.conf` → `~/.config/environment.d/10-local-bin.conf`（symlink）
- 初始夜间主题状态 → `~/.local/state/waybar/theme.css`（chezmoi `create_` 首次写入）

## 常用命令

```bash
# 编译并安装原生 C11 辅助程序至 ~/.local/bin
make -C desktop-utils/waybar/src install

# 切换昼夜主题 / 切换自动隐藏模式
~/.config/waybar/scripts/theme.sh --toggle
~/.config/waybar/scripts/autohide.sh --toggle
```
