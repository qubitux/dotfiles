# noctalia

Wayland 一体化桌面外壳（Noctalia V5，原生 C++ + Luau 插件体系）配置与配套的 GTK3 / GTK4 初始外观基线，原生支持 **Hyprland** 与 **Niri**。

## 作用与特性

- **一体化桌面组件**：集成三段式胶囊顶栏（启动器、工作区、MPRIS 媒体、时钟、托盘、音量、电池、通知、会话菜单）、智能隐藏 Dock、控制中心、OSD、壁纸管理与空闲锁屏。
- **配置分层**：手写声明配置存放于 `~/.config/noctalia/config.toml`（软链回仓库，Noctalia 永不覆盖）；通过 GUI 面板修改的覆盖项自动写入 `~/.local/state/noctalia/settings.toml`。
- **GTK3 / GTK4 动态配色联动**：
  - `config.toml` 启用内置 `[theme.templates]` 的 `gtk3` 与 `gtk4` 模板；
  - 每次切换壁纸或深浅模式时，Noctalia 自动生成 `~/.config/gtk-{3.0,4.0}/noctalia.css`，通过内置 `apply.sh` 注入 `@import` 到 `gtk.css`，并用 `gsettings` 在 `adw-gtk3` / `adw-gtk3-dark` 间切换；
  - `gtk-3.0/settings.ini` 与 `gtk-4.0/settings.ini` 通过 `chezmoi` 的 `create_` 属性提供初始基线（字体、指针大小、深色偏好与 `adw-gtk3-dark`），避免与运行时深浅切换产生冲突。

## 文件说明

| 路径 | 说明 |
| :--- | :--- |
| `config.toml` | Noctalia V5 主配置（外观、顶栏、Dock、主题模板、壁纸、空闲与部件参数） |
| `gtk-3.0/settings.ini` | GTK3 初始主题、字体、抗锯齿与指针基线 |
| `gtk-4.0/settings.ini` | GTK4 初始主题、字体与指针基线 |

## 部署目标

- `desktop-utils/shell/noctalia/config.toml` → `~/.config/noctalia/config.toml`（symlink）
- `desktop-utils/shell/noctalia/gtk-3.0/settings.ini` → `~/.config/gtk-3.0/settings.ini`（create）
- `desktop-utils/shell/noctalia/gtk-4.0/settings.ini` → `~/.config/gtk-4.0/settings.ini`（create）

> `~/.config/gtk-3.0/gtk.css` 与 `~/.config/gtk-4.0/gtk.css` 留给 Noctalia 内置模板自动生成与管理，不通过 `chezmoi` 托管。

## 依赖安装（Arch Linux）

```bash
# 安装 Noctalia 与 GTK3 现代主题引擎（GTK4 配色同步所需）
sudo pacman -S noctalia adw-gtk-theme xdg-desktop-portal
```

> 如环境里手动导出过全局 `GTK_THEME` 环境变量，请先移除，否则会覆盖 `gsettings` 导致动态深浅切换失效。

## 常用命令

```bash
# 通过 chezmoi 部署配置
chezmoi apply ~/.config/noctalia ~/.config/gtk-3.0 ~/.config/gtk-4.0

# 查看 Noctalia 可用内置/社区主题模板
noctalia theme --list-templates

# 手动确认当前 GTK 主题状态
gsettings get org.gnome.desktop.interface gtk-theme
gsettings get org.gnome.desktop.interface color-scheme
```
