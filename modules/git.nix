# git 模块：链接通用 ~/.gitconfig（本机代理/覆盖项请写入 ~/.gitconfig.local）。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.git.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.cli.enable;
    description = "是否部署通用 Git 配置（~/.gitconfig）。";
  };

  config = lib.mkIf cfg.git.enable {
    home.packages = lib.mkIf cfg.installCliPackages [ pkgs.git ];
    home.file.".gitconfig".source = helpers.mkLink "git/gitconfig";
  };
}
