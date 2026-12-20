# 统一 Home Manager 入口模块：集中配置非 NixOS 基础环境并导入全部子模块。
{ config, lib, ... }:

let
  cfg = config.dotfiles;
in
{
  imports = [
    ./options.nix
    ./tmux.nix
    ./zsh.nix
    ./git.nix
    ./lazygit.nix
    ./nvim.nix
    ./emacs.nix
    ./kitty.nix
    ./niri.nix
    ./hyprland.nix
    ./waybar.nix
    ./wofi.nix
    ./fuzzel.nix
    ./mako.nix
    ./swayidle.nix
    ./swaylock.nix
    ./udiskie.nix
    ./gammastep.nix
  ];

  config = lib.mkIf cfg.genericLinux {
    # 非 NixOS Linux 通用适配（XDG_DATA_DIRS、locale、systemd 用户环境等）
    targets.genericLinux.enable = lib.mkDefault true;
    # 允许 home-manager 自我管理，防止首次 switch 后丢失 home-manager 命令
    programs.home-manager.enable = lib.mkDefault true;
    home.sessionPath = [ "$HOME/.local/bin" ];
  };
}
