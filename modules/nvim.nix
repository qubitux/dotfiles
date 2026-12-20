# nvim 模块：链接 MyLazyVim 子仓库（nvim/）至 ~/.config/nvim。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.nvim.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.editors.enable;
    description = "是否部署 Neovim (MyLazyVim) 配置至 ~/.config/nvim。";
  };

  config = lib.mkIf cfg.nvim.enable {
    home.packages = lib.mkIf cfg.installCliPackages (with pkgs; [
      neovim
      ripgrep
      fd
      lua51Packages.lua
    ]);

    xdg.configFile."nvim" = helpers.mkDirEntry "nvim";
  };
}
