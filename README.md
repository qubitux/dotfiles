# dotfiles

极简个人配置仓库：顶层**一个目录一个配置**，通过单一脚本 `./apply.sh` 以软链接方式直接应用到 `$HOME`，零外部依赖，修改配置即生效。

## 目录结构

| 模块 | 仓库路径 | 部署目标 | 说明 |
| :--- | :--- | :--- | :--- |
| `git` | `git/gitconfig` | `~/.gitconfig` | Git 通用配置（引入 `~/.gitconfig.local`） |
| `zsh` | `zsh/{zshrc,starship.toml,sheldon.toml}` | `~/.zshrc`, `~/.config/starship.toml`, `~/.config/sheldon/plugins.toml` | Zsh + Starship + Sheldon（引入 `~/.zshrc.local`） |
| `tmux` | `tmux/tmux.conf` | `~/.config/tmux/tmux.conf` | Tmux 配置 |
| `lazygit` | `lazygit/config.yml` | `~/.config/lazygit/config.yml` | Lazygit 配置 |
| `nvim` | `nvim/` | `~/.config/nvim` | LazyVim 配置（`git subtree`） |
| `doom` | `doom/` | `~/.config/doom` | Doom Emacs 配置（`git subtree`，默认） |
| `emacs` | `emacs/{init.el,lisp,snippets}` | `~/.emacs.d/*` | 原生 Emacs 配置（`git subtree`，与 `doom` 互斥） |
| `kitty` | `kitty/{kitty.conf,Gruvbox Dark Soft.conf}` | `~/.config/kitty/*` | Kitty 终端与主题（`git subtree`） |
| `wezterm` | `wezterm/wezterm.lua` | `~/.wezterm.lua` | WezTerm 终端配置（由 chezmoi 引用，不走 `apply.sh`） |
| `niri` | `niri/niri/{config.kdl,dms}` | `~/.config/niri/*` | Niri 合成器配置（`git subtree`） |
| `hypr` | `hypr/hyprland.conf` | `~/.config/hypr/hyprland.conf` | Hyprland 配置 |
| `waybar` | `waybar/{config,config-autohide.json,style.css,menus,calendar,themes,scripts,rofi,fuzzel}` | `~/.config/waybar/*`, `~/.config/rofi/*`, `~/.config/fuzzel/fuzzel.ini` | Waybar 状态栏、C11 日历与自动隐藏配置、昼夜主题及配套启动器（执行 `waybar` 自动应用全部） |
| `rofi` | `waybar/rofi/{config.rasi,launcher.rasi,scripts}` | `~/.config/rofi/*` | 单独应用 Rofi 原生 Wayland 启动器与 Lua 分类引擎 |
| `fuzzel` | `waybar/fuzzel/fuzzel.ini` | `~/.config/fuzzel/fuzzel.ini` | 单独应用 Fuzzel 轻量启动器 |
| `mako` | `mako/config` | `~/.config/mako/config` | Mako 通知配置 |
| `swayidle` | `swayidle/config` | `~/.config/swayidle/config` | Swayidle 空闲策略 |
| `swaylock` | `swaylock/config` | `~/.config/swaylock/config` | Swaylock 锁屏配置 |
| `udiskie` | `udiskie/config.yml` | `~/.config/udiskie/config.yml` | Udiskie 自动挂载配置 |
| `gammastep` | `gammastep/config.ini` | `~/.config/gammastep/config.ini` | Gammastep 护眼色温配置 |
| `systemd` | `{gammastep,mako,swaybg,swayidle,udiskie,waybar/services}/*.{service,timer}` | `~/.config/systemd/user/*` | 跨平台 systemd 用户服务与昼夜主题定时器 |

## 使用方法

```bash
# 查看所有模块与映射路径
./apply.sh list

# 查看当前链接状态
./apply.sh status

# 按需应用单个或多个模块（目标已有文件会自动备份为 *.bak.<时间戳>）
./apply.sh git zsh tmux nvim

# 应用常用分组
./apply.sh cli      # git zsh tmux lazygit nvim doom
./apply.sh all      # 全部常规模块（不含 emacs 与 systemd）

# 预览操作（不实际改动文件）
./apply.sh --dry-run all

# 取消软链接（仅移除指向本仓库的软链）
./apply.sh unlink zsh tmux
```

### WezTerm（chezmoi 管理）

`wezterm/wezterm.lua` 不加入 `apply.sh`，而是让 chezmoi 源目录中的 `dot_wezterm.lua` 软链引用本仓库文件，再由 `chezmoi apply` 同步到 `~/.wezterm.lua`（避免 `apply.sh` 与 chezmoi 同时接管同一目标互相覆盖）：

```bash
# 在仓库根目录执行一次：让 chezmoi 源目录条目引用本仓库的 wezterm 配置
mkdir -p "$(chezmoi source-path)"
ln -sfn "$(pwd)/wezterm/wezterm.lua" "$(chezmoi source-path)/dot_wezterm.lua"

# 修改 wezterm/wezterm.lua 后同步到 ~/.wezterm.lua
chezmoi apply ~/.wezterm.lua
```

### 可选步骤

- **本机私密/局部配置**（不纳入 Git）：
  - Git：参考 [git/gitconfig.local.example](git/gitconfig.local.example) 创建 `~/.gitconfig.local`
  - Zsh：创建 `~/.zshrc.local`
- **编译 Waybar 原生 C11 辅助工具**（`waybar-calendar-panel` 与 `waybar-autohide`，安装至 `~/.local/bin/`）：
  ```bash
  # Arch / Ubuntu / Fedora（安装 gtk3、gtk-layer-shell、pkg-config、gcc 后）
  make -C waybar/src install

  # NixOS（使用 nixos-config 锁定的同版本 GTK3 / gtk-layer-shell 编译，受 GC-root 保护）
  nix develop ~/nixos-config#waybar --command make -C waybar/src install
  ```
- **启用 systemd 用户服务**（如执行了 `./apply.sh systemd`）：
  ```bash
  systemctl --user daemon-reload
  systemctl --user enable --now \
    gammastep.service mako.service swaybg.service swayidle.service udiskie.service \
    waybar-theme.timer waybar-autohide-restore.service waybar-calendar-daemon.service
  ```

## 新增配置

1. 在仓库根目录创建 `<app>/` 并放入配置文件。
2. 在 [apply.sh](apply.sh) 顶部的 `LINKS` 数组中追加一行 `"<app>|<仓库路径>|<目标路径>"`（如需纳入 `all` 分组，同步加到 `ALL_MODULES`）。

## Subtree 子仓库同步

```bash
./scripts/subtree.sh list
./scripts/subtree.sh pull <name|all>
./scripts/subtree.sh push <name>
./scripts/subtree.sh add <name> <repo-url> [branch]
```
