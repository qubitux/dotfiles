# kitty 模块：链接 kitty-config 子仓库中的 kitty.conf 与 Gruvbox 主题文件。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.kitty.enable = lib.mkOption {
    type = lib.types.bool;
    default = false;
    description = "是否部署 Kitty 终端配置至 ~/.config/kitty/。";
  };

  config = lib.mkIf cfg.kitty.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.kitty ];

    xdg.configFile."kitty/kitty.conf".source = helpers.mkLink "kitty/kitty.conf";
    xdg.configFile."kitty/Gruvbox Dark Soft.conf".source = helpers.mkLink "kitty/Gruvbox Dark Soft.conf";
  };
}
