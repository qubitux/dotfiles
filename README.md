# dotfiles

极简个人配置仓库：顶层按功能分类组织（`desktop-utils/`、`windows-manager/`、`terminal-emulator/`、`editor-tools/`、`develop-tools/`、`zsh/`，保留 4 个 `git subtree` 子仓库），通过 [`.chezmoiroot`](.chezmoiroot) 指向 `home/` 映射层，由原生 **[chezmoi](https://www.chezmoi.io/)** 统一管理与部署（无自定义部署 Shell 脚本）。

- 常规 Linux/Unix 配置以软链接方式部署（`symlink_*.tmpl`），修改 `$HOME` 下配置即直接同步仓库；
- `wezterm` 以普通副本部署（`dot_wezterm.lua.tmpl`），跨 Linux / macOS / Windows 通用；
- Waybar 夜间初始主题通过 `chezmoi` 原生 `create_` 属性首次写入，不覆盖后续昼夜切换状态。

## 目录结构

| 分类 | 模块 | 仓库路径 | 部署目标 | 部署方式 | 说明 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `develop-tools` | `git` | `develop-tools/git/gitconfig` | `~/.gitconfig` | symlink | Git 通用配置（引入 `~/.gitconfig.local`） |
| `develop-tools` | `tmux` | `develop-tools/tmux/tmux.conf` | `~/.config/tmux/tmux.conf` | symlink | Tmux 配置 |
| `develop-tools` | `lazygit` | `develop-tools/lazygit/config.yml` | `~/.config/lazygit/config.yml` | symlink | Lazygit 配置 |
| `zsh` | `zsh` | `zsh/{zshrc,starship.toml,sheldon.toml}` | `~/.zshrc`, `~/.config/starship.toml`, `~/.config/sheldon/plugins.toml` | symlink | Zsh + Starship + Sheldon（引入 `~/.zshrc.local`） |
| `editor-tools` | `nvim` | `editor-tools/nvim/` | `~/.config/nvim` | symlink | LazyVim 配置（`git subtree`） |
| `editor-tools` | `doom` | `editor-tools/doom/` | `~/.config/doom` | symlink | Doom Emacs 配置（`git subtree`，默认） |
| `editor-tools` | `emacs` | `editor-tools/emacs/{init.el,lisp,snippets}` | `~/.emacs.d/*` | symlink | 原生 Emacs 配置（`git subtree`，与 `doom` 互斥） |
| `editor-tools` | `fcitx5` | `editor-tools/fcitx5/{config,profile,conf,environment.d}` | `~/.config/fcitx5/*`, `~/.config/environment.d/fcitx5.conf` | symlink | Fcitx5 输入法配置（双拼/Mozc/自然码/Rime 与环境变量） |
| `terminal-emulator` | `kitty` | `terminal-emulator/kitty/{kitty.conf,Gruvbox Dark Soft.conf}` | `~/.config/kitty/*` | symlink | Kitty 终端与主题 |
| `terminal-emulator` | `wezterm` | `terminal-emulator/wezterm/wezterm.lua` | `~/.wezterm.lua` | copy | WezTerm 跨平台终端配置（Linux / macOS / Windows） |
| `windows-manager` | `niri` | `windows-manager/niri/niri/{config.kdl,dms}` | `~/.config/niri/*` | symlink | Niri 合成器配置（`git subtree`） |
| `windows-manager` | `hypr` | `windows-manager/hypr/{hyprland.lua,hyprland.conf}` | `~/.config/hypr/{hyprland.lua,hyprland.conf}` | symlink | Hyprland 配置（`hyprland.lua` 用于 v0.57+，`hyprland.conf` 保留旧版兼容） |
| `desktop-utils` | `noctalia` | `desktop-utils/shell/noctalia/{config.toml,gtk-3.0/settings.ini,gtk-4.0/settings.ini}` | `~/.config/noctalia/config.toml`, `~/.config/gtk-{3.0,4.0}/settings.ini` | symlink / create | Noctalia V5 桌面外壳配置与 GTK3/GTK4 动态主题基线（`shell = "noctalia"`，默认） |
| `desktop-utils` | `quickshell` | `desktop-utils/shell/quickshell/` | `~/.config/quickshell` | symlink | Quickshell 琉璃状态栏（`shell = "quickshell"`，与 `noctalia`/`waybar` 互斥） |
| `desktop-utils` | `waybar` 套件 | `desktop-utils/{waybar,mako,swaybg,swayidle,swaylock,udiskie,gammastep}` | `~/.config/{waybar,rofi,fuzzel,mako,swayidle,swaylock,udiskie,gammastep}`, `~/.local/state/waybar/*`, `~/.config/systemd/user/*` | symlink / create | 传统 Waybar 散装桌面套件与 systemd 服务（仅 `shell = "waybar"` 时启用，默认不部署/不编译） |
| `desktop-utils` | `desktop-shell` | `home/dot_local/bin/executable_desktop-shell.tmpl` | `~/.local/bin/desktop-shell` | template | 统一桌面外壳启动入口，由 Hyprland 与 Niri 共用，保证单壳互斥生效 |

> `home/` 目录仅存放 `chezmoi` 源配置（[`.chezmoi.toml.tmpl`](home/.chezmoi.toml.tmpl)、[`.chezmoidata.toml`](home/.chezmoidata.toml)、[`.chezmoiignore`](home/.chezmoiignore)）与声明式映射模板，`scripts/` 存放仓库维护脚本，真实配置文件按分类存放在顶层对应分类目录中。

## 使用方法（原生 `chezmoi`）

### 1. 初始化

```bash
# 方式 A：使用本地已克隆的仓库
chezmoi init --source ~/dotfiles

# 方式 B：新机器直接从 Git 仓库拉取并初始化
chezmoi init <your-repo-url>
```

初始化时会交互式选择当前机器的部署开关（仅保存到本机 `~/.config/chezmoi/chezmoi.toml`，默认兜底值见 [`home/.chezmoidata.toml`](home/.chezmoidata.toml)）：

- `profile`：`full`（CLI + 桌面）/ `cli`（终端与编辑器）/ `minimal`（仅 Git + WezTerm）
- `emacs`：`doom` / `emacs` / `none`（`doom` 与原生 `emacs` 互斥）
- `desktop`：是否启用 Linux Wayland 桌面与 Kitty 配置
- `shell`：`noctalia`（默认）/ `quickshell` / `waybar` / `none`（四者互斥，仅选中的外壳会被部署并由 `~/.local/bin/desktop-shell` 启动；`desktop-utils/` 下除 `shell/` 外的所有传统散装组件仅在 `shell = "waybar"` 时启用）
- `systemd`：是否启用 Waybar 套件的 systemd 用户服务（仅 `shell = "waybar"` 时生效）
- `wezterm`：是否部署 `~/.wezterm.lua`

### 2. 日常管理命令

```bash
# 查看当前配置下所有可用/已启用的部署目标
chezmoi managed

# 查看当前机器的模板变量与模块开关
chezmoi data

# 查看当前部署状态与差异
chezmoi status
chezmoi diff

# 预览部署操作（不修改任何文件）
chezmoi apply --dry-run --verbose

# 应用全部已启用模块
chezmoi apply -v

# 按需单独应用指定目标或目录
chezmoi apply ~/.gitconfig ~/.zshrc ~/.config/nvim
chezmoi apply ~/.config/waybar ~/.config/rofi ~/.config/fuzzel

# 重新选择本机部署档位/开关，或直接编辑本机配置
chezmoi init --prompt
chezmoi edit-config

# 取消托管某个目标
chezmoi forget ~/.config/hypr/hyprland.conf
```

### 可选步骤

- **本机私密/局部配置**（不纳入 Git）：
  - Git：参考 [develop-tools/git/gitconfig.local.example](develop-tools/git/gitconfig.local.example) 创建 `~/.gitconfig.local`
  - Zsh：创建 `~/.zshrc.local`
- **Rofi 分类应用启动器依赖（统一 Lua 5.4）**：
  - Arch Linux：`sudo pacman -S rofi lua54`（即可启用左侧分类菜单；推荐可选安装 `lua54-filesystem` 开启零子进程扫描加速）
  - NixOS：已由 `nixos-config` 自动提供 `rofi` 与 `lua5.4` + `luafilesystem`
  - 分类菜单通过点击 Waybar 左上角图标（`~/.config/waybar/scripts/launcher.sh`）启动；直接执行 `rofi -show drun` 仅为无分类栏的基础模式
- **编译 Waybar 原生 C11 辅助工具**（`waybar-calendar-panel`、`waybar-autohide` 与 `waybar-tray-panel`，安装至 `~/.local/bin/`）：
  ```bash
  # Arch / Ubuntu / Fedora（安装 gtk3、gtk-layer-shell、pkg-config、gcc 后）
  make -C desktop-utils/waybar/src install

  # NixOS（使用 nixos-config 锁定的同版本 GTK3 / gtk-layer-shell 编译，受 GC-root 保护）
  nix develop ~/nixos-config#waybar --command make -C desktop-utils/waybar/src install
  ```
- **启用 systemd 用户服务**（如在 `chezmoi init` 中启用了 `systemd = true`）：
  ```bash
  systemctl --user daemon-reload
  systemctl --user enable --now \
    gammastep.service mako.service swaybg.service swayidle.service udiskie.service \
    waybar-theme.timer waybar-autohide-restore.service waybar-calendar-daemon.service waybar-tray-daemon.service
  ```

## 新增配置

1. 在对应分类目录下创建 `<category>/<app>/` 并放入配置文件。
2. 在 `home/` 对应目标位置新建模板文件：
   - **软链部署（修改即生效）**：例如目标 `~/.config/<app>/config.toml` -> 新建 `home/dot_config/<app>/symlink_config.toml.tmpl`，内容：
     ```gotemplate
     {{- joinPath .chezmoi.workingTree "<category>/<app>/config.toml" -}}
     ```
   - **副本部署（跨平台普通文件）**：例如目标 `~/.foo` -> 新建 `home/dot_foo.tmpl`，内容：
     ```gotemplate
     {{- include (joinPath .chezmoi.workingTree "<category>/<app>/foo") -}}
     ```
3. 如需按系统或开关条件启用，在 [`home/.chezmoiignore`](home/.chezmoiignore) 中补充对应忽略规则。
4. 运行 `chezmoi diff && chezmoi apply` 完成部署。

## Subtree 子仓库同步

```bash
./scripts/subtree.sh list
./scripts/subtree.sh pull <name|all>
./scripts/subtree.sh push <name>
./scripts/subtree.sh add <prefix> <repo-url> [branch]
```
