# fuzzel 模块：部署 Fuzzel 轻量级 Wayland 应用启动器配置。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.fuzzel.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.wayland.enable;
    description = "是否部署 Fuzzel 配置至 ~/.config/fuzzel/fuzzel.ini。";
  };

  config = lib.mkIf cfg.fuzzel.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.fuzzel ];

    xdg.configFile."fuzzel/fuzzel.ini".source = helpers.mkLink "fuzzel/fuzzel.ini";
  };
}
