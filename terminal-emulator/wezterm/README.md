# wezterm

跨平台（Linux / macOS / Windows）GPU 加速终端模拟器配置模块，使用 Lua 编写并根据目标平台自动适配渲染后端与字体。

## 作用与特性

- **智能 GPU 与后端选择**：自动枚举系统 GPU 并按平台打分（macOS 优先 `Metal`，Windows/Linux 优先 `Vulkan` → `Gl` 以规避 Dx12 透明缺陷，优先独显），无可用 GPU 时回退至 `OpenGL`。
- **跨平台字体与字重适配**：Linux/macOS 使用 `JetBrainsMono Nerd Font`（Regular），Windows 自动映射为 `JetBrainsMono NF`（Medium），避免缺字重警告。
- **半透明与背景图**：`window_background_opacity = 0.8`，隐藏标题栏仅保留可缩放边框（`RESIZE`），叠加 `~/Pictures/wallpaper.jpg` 低透明度（`0.05`）背景图层。

## 文件说明

| 文件 | 说明 |
| :--- | :--- |
| `wezterm.lua` | WezTerm 跨平台主配置脚本 |

## 部署目标

- `wezterm.lua` → `~/.wezterm.lua`（普通文件副本 copy，跨平台通用，修改后执行 `chezmoi apply ~/.wezterm.lua` 同步）
