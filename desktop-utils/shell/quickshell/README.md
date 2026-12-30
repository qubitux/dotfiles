# quickshell

基于 Qt6/QML 的 Wayland 悬浮琉璃状态栏模块，复刻了 `desktop-utils/waybar` 的三段式布局、昼夜主题配色与弹窗交互，当前作为 **Hyprland** 默认顶栏使用。

## 作用与特性

- **三段式顶栏布局**：
  - 左侧：应用启动器入口（`AppsModule`）、Hyprland 工作区与窗口任务栏图标（`WorkspacesModule`，支持滚轮切工作区与溢出角标）、MPRIS 媒体播放控制（`MprisModule`）。
  - 中间：固定居中时钟与农历日历/媒体中心弹窗（`ClockModule` + `CalendarPopup`）。
  - 右侧：原生 SNI 系统托盘与 DBusMenu 右键菜单（`TrayModule`）、屏幕背光、USB 挂载、网络、内存、PipeWire 音频、昼夜主题切换、电池与电源菜单（`BatteryModule`）。
- **昼夜主题实时同步**：`Theme.qml` 监听 `~/.local/state/waybar/theme-state` 并联动 `theme.sh`，支持 Catppuccin Mocha（夜间）与 Latte（日间）即时切换。
- **毛玻璃视觉**：`WlrLayershell.namespace` 为 `quickshell-bar`，配合 Hyprland 的 `layer_rule` 实现顶部透明模糊与窗口独占空间（`ExclusionMode.Auto`）。

## 文件说明

| 路径 | 说明 |
| :--- | :--- |
| `shell.qml` | Quickshell 入口文件，为所有已连接屏幕实例化 `Bar` |
| `Bar.qml` | 顶栏主容器、三段式布局、Tooltip 与空白处右键菜单 |
| `theme/` | `Theme.qml` 单例主题配色、字体尺寸与昼夜状态同步 |
| `components/` | 通用组件（`BarPill`、`BarTooltip`、`GlassPopup`、`ContextMenuPopup`） |
| `modules/` | 各功能状态栏模块与日历/电源弹窗 |

## 部署目标

- `desktop-utils/quickshell/` → `~/.config/quickshell`（目录 symlink）

## 常用命令

```bash
# 后台防重启动 / 查看运行实例
quickshell -d -n
qs list

# 查看日志或重载配置
qs log
qs kill && quickshell -d -n
```
