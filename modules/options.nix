# 公共选项定义：允许单个模块被独立导入，也支持通过 modules/default.nix 统一配置。
{ config, lib, ... }:

let
  inherit (lib) mkOption types;
in
{
  options.dotfiles = {
    path = mkOption {
      type = types.str;
      default = "${config.home.homeDirectory}/dotfiles";
      description = "本地 dotfiles 仓库的绝对路径（当 mutable = true 时用于 mkOutOfStoreSymlink）。";
    };

    mutable = mkOption {
      type = types.bool;
      default = true;
      description = ''
        true: 使用 mkOutOfStoreSymlink 直连本地 ~/dotfiles，支持热编辑与程序回写（如 niri DMS、LazyVim lazy-lock.json）；
        false: 使用 /nix/store 只读链接，适合不克隆仓库直接远程构建。
      '';
    };

    genericLinux = mkOption {
      type = types.bool;
      default = true;
      description = "启用 targets.genericLinux 与 programs.home-manager（面向非 NixOS 系统）。";
    };

    installCliPackages = mkOption {
      type = types.bool;
      default = true;
      description = "是否通过 Nix 安装跨发行版 CLI 工具（tmux、zsh、lazygit、neovim、ripgrep、fd 等）。";
    };

    installDesktopPackages = mkOption {
      type = types.bool;
      default = false;
      description = ''
        是否通过 Nix 安装桌面/GUI 软件包（kitty、niri、hyprland、waybar、swaylock、emacs 等）。
        非 NixOS 系统默认关闭，建议由宿主发行版包管理器（如 pacman/apt）安装以避免 OpenGL/EGL 与 PAM 兼容问题。
      '';
    };

    cli.enable = mkOption {
      type = types.bool;
      default = true;
      description = "批量启用基础终端配置（tmux、zsh、git、lazygit）。";
    };

    editors.enable = mkOption {
      type = types.bool;
      default = true;
      description = "批量启用编辑器配置（nvim、emacs）。";
    };

    wayland.enable = mkOption {
      type = types.bool;
      default = false;
      description = "批量启用 Wayland 桌面配套组件（waybar、wofi、fuzzel、mako、swayidle、swaylock、udiskie、gammastep）。";
    };
  };
}
