# udiskie 模块：部署 Udiskie 可移动设备自动挂载配置至 ~/.config/udiskie/config.yml。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.udiskie.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.wayland.enable;
    description = "是否部署 Udiskie 配置至 ~/.config/udiskie/config.yml。";
  };

  config = lib.mkIf cfg.udiskie.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.udiskie ];

    xdg.configFile."udiskie/config.yml".source = helpers.mkLink "udiskie/config.yml";
  };
}
