# niri 模块：链接 niri-config 子仓库中的 niri/config.kdl 与 niri/dms 至 ~/.config/niri/。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.niri.enable = lib.mkOption {
    type = lib.types.bool;
    default = false;
    description = "是否部署 Niri 配置至 ~/.config/niri/{config.kdl,dms}。";
  };

  config = lib.mkIf cfg.niri.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.niri ];

    xdg.configFile."niri/config.kdl".source = helpers.mkLink "niri/niri/config.kdl";
    xdg.configFile."niri/dms" = helpers.mkDirEntry "niri/niri/dms";
  };
}
