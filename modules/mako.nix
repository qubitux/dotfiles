# mako 模块：部署 Mako Wayland 通知守护进程配置。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.mako.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.wayland.enable;
    description = "是否部署 Mako 配置至 ~/.config/mako/config。";
  };

  config = lib.mkIf cfg.mako.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.mako ];

    xdg.configFile."mako/config".source = helpers.mkLink "mako/config";
  };
}
