# SPDX-License-Identifier: BSD-2-Clause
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

  files = import ./lua.nix {
    inherit lib pkgs cfg;
    shale = cfg.package;
  };
  # What options.nix declares, compared with a module where nothing is set.
  unset = (lib.evalModules { modules = [ ./options.nix ]; }).config.programs.shale;
  configured = lib.any (name: cfg.${name} != unset.${name}) (lib.attrNames unset);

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
  imports = [
    ./options.nix
    (import ./package-option.nix self)
  ];

  options.programs.shale = {
    enable = lib.mkEnableOption "the shale Wayland compositor and its session";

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
    # Only when something is set: shale reads it for users without a config of their own.
    environment.etc = lib.mkIf configured { "xdg/shale".source = files; };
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
