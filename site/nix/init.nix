# SPDX-License-Identifier: BSD-2-Clause
# The init.lua that the home-manager module writes from example.nix. The Lua, Nix and shalec demo shows both, and
# site/capture.py evaluates it:
#   nix eval --raw --impure --expr 'import ./site/nix/init.nix { flake = builtins.getFlake "git+file://$PWD"; }'
{ flake }:
let
  pkgs = flake.inputs.nixpkgs.legacyPackages.${builtins.currentSystem};
  inherit (pkgs) lib;
  home = lib.evalModules {
    specialArgs = { inherit pkgs; };
    modules = [
      flake.homeManagerModules.default
      { options.xdg.configFile = lib.mkOption { type = lib.types.attrsOf lib.types.anything; }; }
      ./example.nix
    ];
  };
in
builtins.readFile home.config.xdg.configFile."shale/init.lua".source
