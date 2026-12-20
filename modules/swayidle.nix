# swayidle 模块：部署 swayidle 配置（兼容 Niri 与 Hyprland），并在非 NixOS 上提供可选 systemd 用户服务。
{ config, lib, pkgs, ... }:

let
  cfg = config.dotfiles;
  helpers = import ./lib.nix { inherit config; };
  swayidleExec =
    if cfg.installDesktopPackages then
      "${lib.getExe pkgs.swayidle} -w"
    else
      "/usr/bin/env swayidle -w";
in
{
  imports = [ ./options.nix ];

  options.dotfiles.swayidle = {
    enable = lib.mkOption {
      type = lib.types.bool;
      default = cfg.wayland.enable;
      description = "是否部署 swayidle 配置至 ~/.config/swayidle/config。";
    };

    enableService = lib.mkOption {
      type = lib.types.bool;
      default = true;
      description = "是否注册 swayidle systemd 用户服务（仅在 WAYLAND_DISPLAY 存在时启动）。";
    };
  };

  config = lib.mkIf cfg.swayidle.enable {
    home.packages = lib.mkIf cfg.installDesktopPackages [ pkgs.swayidle ];

    xdg.configFile."swayidle/config".source = helpers.mkLink "swayidle/config";

    systemd.user.services.swayidle = lib.mkIf cfg.swayidle.enableService {
      Unit = {
        Description = "Idle manager for Wayland";
        Documentation = "man:swayidle(1)";
        ConditionEnvironment = "WAYLAND_DISPLAY";
        PartOf = [ "graphical-session.target" ];
        After = [ "graphical-session.target" ];
      };

      Service = {
        Type = "simple";
        Restart = "on-failure";
        KillMode = "process";
        Environment = [
          "PATH=${config.home.homeDirectory}/.nix-profile/bin:/usr/local/bin:/usr/bin:/bin:${lib.makeBinPath [ pkgs.bash ]}"
        ];
        ExecStart = swayidleExec;
      };

      Install.WantedBy = [ "graphical-session.target" ];
    };
  };
}
