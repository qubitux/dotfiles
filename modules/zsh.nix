# zsh 模块：配置 zsh（语法高亮、自动补全、自动建议、Powerlevel10k）并链接 ~/.p10k.zsh。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.zsh.enable = lib.mkOption {
    type = lib.types.bool;
    default = cfg.cli.enable;
    description = "是否启用 zsh 与 Powerlevel10k 配置。";
  };

  config = lib.mkIf cfg.zsh.enable {
    programs.zsh = {
      enable = true;
      enableCompletion = true;
      autosuggestion.enable = true;
      syntaxHighlighting.enable = true;
      defaultKeymap = "emacs";

      plugins = [
        {
          name = "zsh-powerlevel10k";
          src = "${pkgs.zsh-powerlevel10k}/share/zsh-powerlevel10k";
          file = "powerlevel10k.zsh-theme";
        }
      ];

      initContent = ''
        [[ -f ~/.p10k.zsh ]] && source ~/.p10k.zsh
      '';
    };

    home.file.".p10k.zsh".source = helpers.mkLink "zsh/p10k.zsh";
  };
}
