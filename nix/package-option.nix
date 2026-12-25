# SPDX-License-Identifier: BSD-2-Clause
# The package option of the NixOS and the home-manager module.
self:
{ lib, pkgs, ... }:
{
  options.programs.shale.package = lib.mkOption {
    type = lib.types.package;
    default = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
    defaultText = lib.literalExpression "shale.packages.\${system}.default";
    description = "The shale package.";
  };
}
