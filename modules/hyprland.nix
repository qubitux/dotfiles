# hyprland 模块：部署 Hyprland 配置至 ~/.config/hypr/hyprland.conf。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.hyprland.enable = lib.mkOption {
    type = lib.types.bool;
    default = false;
    description = "是否部署 Hyprland 配置至 ~/.config/hypr/hyprland.conf。";
  };

  config = lib.mkIf cfg.hyprland.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.hyprland ];

    xdg.configFile."hypr/hyprland.conf".source = helpers.mkLink "hypr/hyprland.conf";
  };
}
