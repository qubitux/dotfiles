# dotfiles

面向**非 NixOS Linux 系统**（Arch Linux、Ubuntu、Fedora、开发服务器等）的独立个人配置仓库，基于 **Nix Flake + Home Manager** 声明式管理，外部子配置通过 **`git subtree`** 合并。

## 目录结构

| 目录 | 类型 | 说明 | 部署目标 |
| :--- | :--- | :--- | :--- |
| `niri/` | `git subtree` (`qubitux/niri-config@main`) | Niri 合成器配置与 DMS 片段 | `~/.config/niri/{config.kdl, dms}` |
| `nvim/` | `git subtree` (`qubitux/MyLazyVim@main`) | LazyVim Neovim 配置 | `~/.config/nvim` |
| `doom/` | `git subtree` (`qubitux/MyEmacs@doom`) | Doom Emacs 私有配置（**默认**） | `~/.config/doom` |
| `emacs/` | `git subtree` (`qubitux/MyEmacs@main`) | 原生 Emacs 配置（可选 `flavor = "vanilla"`） | `~/.emacs.d/{init.el, lisp, snippets}` |
| `kitty/` | `git subtree` (`quhongbin/kitty-config@main`) | Kitty 终端与 Gruvbox 主题 | `~/.config/kitty/{kitty.conf, Gruvbox Dark Soft.conf}` |
| `tmux/` | 本仓库直管 | 合并后的统一配置（含 Kitty Graphics 透传） | `~/.config/tmux/tmux.conf` |
| `zsh/` | 本仓库直管 | Zsh + Powerlevel10k 提示符配置 | `~/.zshrc` + `~/.p10k.zsh` |
| `git/` | 本仓库直管 | 通用 Git 配置（末尾 `include ~/.gitconfig.local`） | `~/.gitconfig` |
| `lazygit/` | 本仓库直管 | Lazygit 配置 | `~/.config/lazygit/config.yml` |
| `hypr/` | 本仓库直管 | Hyprland 基础配置骨架 | `~/.config/hypr/hyprland.conf` |
| `waybar/` | 本仓库直管 | 状态栏配置、样式及蓝牙/电源/USB 脚本 | `~/.config/waybar/*` |
| `wofi/` | 本仓库直管 | Wofi 启动器与 dmenu 菜单配置 | `~/.config/wofi/*` |
| `fuzzel/` | 本仓库直管 | Fuzzel 轻量启动器配置 | `~/.config/fuzzel/fuzzel.ini` |
| `mako/` | 本仓库直管 | Wayland 桌面通知配置 | `~/.config/mako/config` |
| `swayidle/` | 本仓库直管 | 空闲锁屏/息屏策略（兼容 Niri 与 Hyprland） | `~/.config/swayidle/config` |
| `swaylock/` | 本仓库直管 | 锁屏外观配置 | `~/.config/swaylock/config` |
| `udiskie/` | 本仓库直管 | 可移动设备自动挂载配置 | `~/.config/udiskie/config.yml` |
| `gammastep/` | 本仓库直管 | 昼夜色温护眼配置 | `~/.config/gammastep/config.ini` |

---

## 在非 NixOS 系统上导入

### 1. 克隆到本地（推荐，默认可热编辑）

```bash
git clone <your-dotfiles-repo-url> ~/dotfiles
cd ~/dotfiles
```

选择需要的 Profile 执行切换：

```bash
# 仅终端 + 编辑器（tmux / zsh / git / lazygit / nvim / doom），适合服务器 / WSL / KDE / GNOME
home-manager switch --flake .#cli

# Niri 桌面环境（cli + kitty + niri + 全部 Wayland 套件）
home-manager switch --flake .#niri

# Hyprland 桌面环境（cli + kitty + hyprland + 全部 Wayland 套件）
home-manager switch --flake .#hyprland

# 全量配置
home-manager switch --flake .#full
```

如果目标机器尚未安装 `home-manager` 命令，可用 Nix 直接引导首次切换（切换完成后 `home-manager` 会自动加入环境）：

```bash
nix run home-manager -- switch --flake .#cli
```

> **提示（热编辑模式）**：默认 `mutable = true`，Home Manager 会通过 `mkOutOfStoreSymlink` 直接链接到 `~/dotfiles/...`，因此修改配置文件会即时生效，且 `niri/dms/*`、`nvim/lazy-lock.json` 等程序回写可直接被 Git 追踪。

### 2. 免克隆远程一键导入（只读 Store 模式）

```bash
nix run home-manager -- switch --flake github:<user>/dotfiles#cli-immutable
# 或全量：
nix run home-manager -- switch --flake github:<user>/dotfiles#full-immutable
```

### 3. 本机专属 Git 配置（代理等）

`git/gitconfig` 默认引入 `~/.gitconfig.local`（不纳入版本控制）。如需配置局域网代理或机器专属用户名，参考 [git/gitconfig.local.example](git/gitconfig.local.example) 创建 `~/.gitconfig.local`。

### 4. 自定义用户名或 Emacs 风格

- **不同用户名**：修改 `flake.nix` 中的 `defaultUser`，或使用 `lib.mkHome { username = "dev"; ... }` 新增 Profile。
- **切回原生 Emacs**：设置 `emacsFlavor = "vanilla"`（或模块选项 `dotfiles.emacs.flavor = "vanilla";`）。
- **由 Nix 安装桌面软件包**：非 NixOS 默认 `installDesktopPackages = false`（推荐由宿主发行版 `pacman`/`apt` 安装 `kitty`/`niri`/`hyprland`/`swaylock` 以避免 OpenGL/EGL 和 PAM 认证问题）；如需由 Nix 统一安装，设为 `installDesktopPackages = true`。

---

## Git Subtree 子仓库同步指南

仓库内置 `scripts/subtree.sh` 封装了 `git subtree` 常用命令：

```bash
# 查看已注册的子仓库列表
./scripts/subtree.sh list

# 从上游拉取更新（单个或全部）
./scripts/subtree.sh pull niri
./scripts/subtree.sh pull doom
./scripts/subtree.sh pull all

# 将在 dotfiles 中对子仓库目录的修改推回上游独立仓库
./scripts/subtree.sh push niri
./scripts/subtree.sh push doom

# 未来接入新的外部配置仓库
./scripts/subtree.sh add <name> <repo-url> [branch]
```
