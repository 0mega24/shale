# The shale session on NixOS: the login entry and the parts that a session needs. The parts are
# defaults of the usual NixOS options, so `services.gnome.gnome-keyring.enable = false` leaves one out.
self:
{
  config,
  lib,
  pkgs,
  ...
}:
let
  cfg = config.programs.shale;

  # The login entry has the full path of the launcher, so the commands need an entry of their own.
  session =
    if cfg.extraSessionCommands == "" then
      cfg.package
    else
      pkgs.symlinkJoin {
        name = "shale-session";
        paths = [ cfg.package ];
        passthru = { inherit (cfg.package) providedSessions; };
        postBuild = ''
          entry=share/wayland-sessions/shale.desktop
          rm $out/bin/shale-session $out/$entry
          ln -s ${pkgs.writeShellScript "shale-session" ''
            ${cfg.extraSessionCommands}
            exec ${cfg.package}/bin/shale-session "$@"
          ''} $out/bin/shale-session
          substitute ${cfg.package}/$entry $out/$entry --replace-fail ${cfg.package}/bin $out/bin
        '';
      };
in
{
  options.programs.shale = {
    enable = lib.mkEnableOption "the shale Wayland compositor and its session";

    package = lib.mkOption {
      type = lib.types.package;
      default = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
      defaultText = lib.literalExpression "shale.packages.\${system}.default";
      description = "The shale package.";
    };

    extraSessionCommands = lib.mkOption {
      type = lib.types.lines;
      default = "";
      example = "export WLR_DRM_DEVICES=/dev/dri/card1";
      description = "Shell commands that run before the session starts.";
    };

    extraPackages = lib.mkOption {
      type = lib.types.listOf lib.types.package;
      default = [ pkgs.xdg-user-dirs ];
      defaultText = lib.literalExpression "[ pkgs.xdg-user-dirs ]";
      description = "Programs to install with shale.";
    };
  };

  config = lib.mkIf cfg.enable {
    environment.systemPackages = [ session ] ++ cfg.extraPackages;
    systemd.packages = [ session ];
    services = {
      displayManager.sessionPackages = [ session ];
      # PipeWire, graphics drivers, fonts and xdg-utils.
      graphical-desktop.enable = lib.mkDefault true;
      gnome.gnome-keyring.enable = lib.mkDefault true;
    };
    programs.dconf.enable = lib.mkDefault true;
    programs.xwayland.enable = lib.mkDefault true;
    security.polkit.enable = lib.mkDefault true;

    xdg.portal = {
      enable = lib.mkDefault true;
      # Not xdg.portal.wlr.enable: it ignores ~/.config/xdg-desktop-portal-wlr, where the user
      # chooses the window picker.
      extraPortals = [
        pkgs.xdg-desktop-portal-wlr
        pkgs.xdg-desktop-portal-gtk
      ];
      configPackages = [ session ];
    };
  };
}
