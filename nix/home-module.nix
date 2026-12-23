# home-manager: writes ~/.config/shale/init.lua. The session itself (login entry, portal, keyring) is
# part of the system: nix/module.nix on NixOS.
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
in
{
  imports = [
    ./options.nix
    (import ./package-option.nix self)
  ];

  options.programs.shale.enable = lib.mkEnableOption "the configuration of the shale Wayland compositor";

  # One link for each file, so other Lua files can stand beside them.
  config.xdg.configFile = lib.mkIf cfg.enable (
    lib.genAttrs' ([ "init" ] ++ lib.attrNames cfg.luaModules) (
      name: lib.nameValuePair "shale/${name}.lua" { source = "${files}/${name}.lua"; }
    )
  );
}
