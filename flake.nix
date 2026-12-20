# 独立 dotfiles Nix Flake：面向非 NixOS Linux 系统（Arch、Ubuntu、Fedora 等）
# 通过 Home Manager 声明式导入个人配置文件。
#
# 常用命令（在非 NixOS 主机上克隆至 ~/dotfiles 后执行）：
#   home-manager switch --flake ~/dotfiles#cli       # 仅终端 + 编辑器 (tmux/zsh/git/lazygit/nvim/doom)
#   home-manager switch --flake ~/dotfiles#niri      # CLI + Kitty + Niri + Wayland 套件
#   home-manager switch --flake ~/dotfiles#hyprland  # CLI + Kitty + Hyprland + Wayland 套件
#   home-manager switch --flake ~/dotfiles#full      # 全部配置
#
# 若目标主机尚未安装 home-manager，可直接零安装引导：
#   nix run home-manager -- switch --flake ~/dotfiles#cli
{
  description = "Standalone personal dotfiles managed with Nix Flake & Home Manager for non-NixOS systems";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.11";
    home-manager = {
      url = "https://github.com/nix-community/home-manager/archive/release-26.11.tar.gz";
      inputs.nixpkgs.follows = "nixpkgs";
    };
  };

  outputs = { self, nixpkgs, home-manager, ... }:
    let
      defaultSystem = "x86_64-linux";
      defaultUser = "xiaoqu";
      defaultStateVersion = "26.05";

      mkHome =
        { username ? defaultUser
        , homeDirectory ? "/home/${username}"
        , system ? defaultSystem
        , stateVersion ? defaultStateVersion
        , dotfilesPath ? "${homeDirectory}/dotfiles"
        , mutable ? true
        , installCliPackages ? true
        , installDesktopPackages ? false
        , enableCli ? true
        , enableEditors ? true
        , emacsFlavor ? "doom"
        , enableKitty ? false
        , enableNiri ? false
        , enableHyprland ? false
        , enableWayland ? false
        , extraModules ? [ ]
        }:
        let
          pkgs = import nixpkgs {
            inherit system;
            config.allowUnfree = true;
          };
        in
        home-manager.lib.homeManagerConfiguration {
          inherit pkgs;
          modules = [
            self.homeManagerModules.default
            {
              home = {
                inherit username homeDirectory stateVersion;
              };

              dotfiles = {
                path = dotfilesPath;
                inherit mutable installCliPackages installDesktopPackages;
                cli.enable = enableCli;
                editors.enable = enableEditors;
                emacs.flavor = emacsFlavor;
                kitty.enable = enableKitty;
                niri.enable = enableNiri;
                hyprland.enable = enableHyprland;
                wayland.enable = enableWayland;
              };
            }
          ] ++ extraModules;
        };
    in
    {
      # 导出自定义构造器，便于在外部 Flake 或不同用户名主机上快速复用
      lib = {
        inherit mkHome;
      };

      # 导出 Home Manager 模块（支持全量导入或单模块按需导入）
      homeManagerModules = {
        default = ./modules;
        tmux = ./modules/tmux.nix;
        zsh = ./modules/zsh.nix;
        git = ./modules/git.nix;
        lazygit = ./modules/lazygit.nix;
        nvim = ./modules/nvim.nix;
        emacs = ./modules/emacs.nix;
        kitty = ./modules/kitty.nix;
        niri = ./modules/niri.nix;
        hyprland = ./modules/hyprland.nix;
        waybar = ./modules/waybar.nix;
        wofi = ./modules/wofi.nix;
        fuzzel = ./modules/fuzzel.nix;
        mako = ./modules/mako.nix;
        swayidle = ./modules/swayidle.nix;
        swaylock = ./modules/swaylock.nix;
        udiskie = ./modules/udiskie.nix;
        gammastep = ./modules/gammastep.nix;
      };

      # 预设的非 NixOS Home Manager Profile
      homeConfigurations = {
        # 1. 纯终端 + 编辑器（适合服务器 / WSL / KDE / GNOME 等已有桌面的非 NixOS 系统）
        cli = mkHome { };

        # 2. Niri Wayland 桌面环境
        niri = mkHome {
          enableKitty = true;
          enableNiri = true;
          enableWayland = true;
        };

        # 3. Hyprland Wayland 桌面环境
        hyprland = mkHome {
          enableKitty = true;
          enableHyprland = true;
          enableWayland = true;
        };

        # 4. 全量配置（CLI + 编辑器 + Kitty + Niri + Hyprland + Wayland 套件）
        full = mkHome {
          enableKitty = true;
          enableNiri = true;
          enableHyprland = true;
          enableWayland = true;
        };

        # 5. 只读 Store 模式（适合不克隆本地仓库，直接从远程 GitHub URL 一键导入）
        cli-immutable = mkHome {
          mutable = false;
        };

        full-immutable = mkHome {
          mutable = false;
          enableKitty = true;
          enableNiri = true;
          enableHyprland = true;
          enableWayland = true;
        };
      };
    };
}
