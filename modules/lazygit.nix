# lazygit 模块：部署 ~/.config/lazygit/config.yml。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.lazygit.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.cli.enable;
    description = "是否部署 Lazygit 配置（~/.config/lazygit/config.yml）。";
  };

  config = lib.mkIf cfg.lazygit.enable {
    home.packages = lib.mkIf cfg.installCliPackages [ pkgs.lazygit ];
    xdg.configFile."lazygit/config.yml".source = helpers.mkLink "lazygit/config.yml";
  };
}
