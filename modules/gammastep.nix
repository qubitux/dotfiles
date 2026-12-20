# gammastep 模块：部署 Gammastep 屏幕色温配置，并在非 NixOS 上提供可选 systemd 用户服务。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
  gammastepExec =
    if cfg.installDesktopPackages then
      lib.getExe pkgs.gammastep
    else
      "/usr/bin/env gammastep";
in
{
  imports = [ ./options.nix ];

  options.dotfiles.gammastep = {
    enable = lib.mkOption {
      type = lib.types.bool;
      default = cfg.wayland.enable;
      description = "是否部署 Gammastep 配置至 ~/.config/gammastep/config.ini。";
    };

    enableService = lib.mkOption {
      type = lib.types.bool;
      default = true;
      description = "是否注册 gammastep systemd 用户服务（仅在 WAYLAND_DISPLAY 存在时启动）。";
    };
  };

  config = lib.mkIf cfg.gammastep.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.gammastep ];

    xdg.configFile."gammastep/config.ini".source = helpers.mkLink "gammastep/config.ini";

    systemd.user.services.gammastep = lib.mkIf cfg.gammastep.enableService {
      Unit = {
        Description = "Color temperature adjustment tool for Wayland";
        Documentation = "man:gammastep(1)";
        ConditionEnvironment = "WAYLAND_DISPLAY";
        PartOf = [ "graphical-session.target" ];
        After = [ "graphical-session.target" ];
      };

      Service = {
        Environment = [
          "PATH=${config.home.homeDirectory}/.nix-profile/bin:/usr/local/bin:/usr/bin:/bin"
        ];
        ExecStart = gammastepExec;
        Restart = "on-failure";
        RestartSec = 3;
      };

      Install.WantedBy = [ "graphical-session.target" ];
    };
  };
}
