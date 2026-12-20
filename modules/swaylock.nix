# swaylock 模块：部署 Swaylock 锁屏配置至 ~/.config/swaylock/config。
# 注：非 NixOS 上建议由宿主包管理器安装 swaylock 以保证 PAM 认证正常。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.swaylock.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.wayland.enable;
    description = "是否部署 Swaylock 配置至 ~/.config/swaylock/config。";
  };

  config = lib.mkIf cfg.swaylock.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.swaylock ];

    xdg.configFile."swaylock/config".source = helpers.mkLink "swaylock/config";
  };
}
