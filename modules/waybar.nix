# waybar 模块：部署 Waybar 配置文件、样式与交互脚本（蓝牙、电源菜单、USB）。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.waybar.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.wayland.enable;
    description = "是否部署 Waybar 配置与脚本至 ~/.config/waybar/。";
  };

  config = lib.mkIf cfg.waybar.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.waybar ];

    xdg.configFile = {
      "waybar/config".source = helpers.mkLink "waybar/config";
      "waybar/style.css".source = helpers.mkLink "waybar/style.css";
      "waybar/scripts/bluetooth.sh" = helpers.mkExecEntry "waybar/scripts/bluetooth.sh";
      "waybar/scripts/power.sh" = helpers.mkExecEntry "waybar/scripts/power.sh";
      "waybar/scripts/usb.sh" = helpers.mkExecEntry "waybar/scripts/usb.sh";
    };
  };
}
