# wofi 模块：部署 Wofi 应用启动器与 dmenu 菜单样式。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.wofi.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.wayland.enable;
    description = "是否部署 Wofi 配置至 ~/.config/wofi/。";
  };

  config = lib.mkIf cfg.wofi.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.wofi ];

    xdg.configFile."wofi/config".source = helpers.mkLink "wofi/config";
    xdg.configFile."wofi/style.css".source = helpers.mkLink "wofi/style.css";
  };
}
