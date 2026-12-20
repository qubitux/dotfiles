# tmux 模块：部署合并后的 ~/.config/tmux/tmux.conf（含 Kitty Graphics 透传）。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.tmux.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.cli.enable;
    description = "是否部署 tmux 配置（~/.config/tmux/tmux.conf）。";
  };

  config = lib.mkIf cfg.tmux.enable {
    home.packages = lib.mkIf cfg.installCliPackages [ pkgs.tmux ];
    xdg.configFile."tmux/tmux.conf".source = helpers.mkLink "tmux/tmux.conf";
  };
}
