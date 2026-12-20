# emacs 模块：默认部署 Doom Emacs 配置（MyEmacs@doom -> ~/.config/doom），
# 也支持通过 dotfiles.emacs.flavor = "vanilla" 切回原生配置（MyEmacs@main -> ~/.emacs.d/{init.el,lisp,snippets}）。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
in
{
  imports = [ ./options.nix ];

  options.dotfiles.emacs = {
    enable = lib.mkOption {
      type = lib.types.bool;
      default = cfg.editors.enable;
      description = "是否部署 Emacs 配置。";
    };

    flavor = lib.mkOption {
      type = lib.types.enum [ "doom" "vanilla" ];
      default = "doom";
      description = ''
        选择 Emacs 配置风格：
        - "doom"（默认）：使用 doom/（MyEmacs@doom 分支），链接至 ~/.config/doom；
        - "vanilla"：使用 emacs/（MyEmacs@main 分支），精准链接至 ~/.emacs.d/{init.el,lisp,snippets}。
      '';
    };
  };

  config = lib.mkIf cfg.emacs.enable (lib.mkMerge [
    {
      home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.emacs ];
    }

    (lib.mkIf (cfg.emacs.flavor == "doom") {
      xdg.configFile."doom" = helpers.mkDirEntry "doom";
      # 把 Doom Emacs 的 bin 目录加入 PATH（若宿主安装了 ~/.config/emacs/bin/doom）
      home.sessionPath = [ "$HOME/.config/emacs/bin" ];
    })

    (lib.mkIf (cfg.emacs.flavor == "vanilla") {
      home.file.".emacs.d/init.el".source = helpers.mkLink "emacs/init.el";
      home.file.".emacs.d/lisp" = helpers.mkDirEntry "emacs/lisp";
      home.file.".emacs.d/snippets" = helpers.mkDirEntry "emacs/snippets";
    })
  ]);
}
