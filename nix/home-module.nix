# SPDX-License-Identifier: BSD-2-Clause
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

  # One link for each file and plugin, so other Lua files can stand beside them.
  config.xdg.configFile = lib.mkIf cfg.enable (
    lib.genAttrs' (
      map (name: "${name}.lua") ([ "init" ] ++ lib.attrNames cfg.luaModules)
      ++ map (name: "plugins/${name}") (lib.attrNames (lib.filterAttrs (_: p: p.enable) cfg.plugins))
    ) (file: lib.nameValuePair "shale/${file}" { source = "${files}/${file}"; })
  );
}
