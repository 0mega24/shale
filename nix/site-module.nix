# SPDX-License-Identifier: BSD-2-Clause
# The docs and demos site on a web server: one nginx virtual host. Apart from the compositor module (module.nix), so a
# server gets no compositor and a desktop no web server. TLS goes on services.nginx.virtualHosts.<hostName>, as for any
# nginx host; docs/building.md has an example.
self:
{
  config,
  lib,
  pkgs,
  ...
}:
let
  cfg = config.services.shale-site;
  # The host serves the site at /, under its own address, and with clips of its own the pages load them from /media/ of
  # this host. Without an address the pages name none: no canonical link and no sitemap.
  root = cfg.package.override (
    {
      base = "/";
      url = if cfg.url == null then "" else cfg.url;
    }
    // lib.optionalAttrs (cfg.media != null) { localMedia = true; }
  );
in
{
  options.services.shale-site = {
    enable = lib.mkEnableOption "the shale docs and demos site on nginx";
    package = lib.mkOption {
      type = lib.types.package;
      default = self.packages.${pkgs.stdenv.hostPlatform.system}.docs;
      defaultText = lib.literalExpression "shale.packages.\${system}.docs";
      description = "The site to serve, at /. It must take the arguments `base`, `url` and `localMedia`, as the default does.";
    };
    media = lib.mkOption {
      type = lib.types.nullOr lib.types.path;
      default = null;
      example = lib.literalExpression "./shale-media";
      description = ''
        A folder or package with the clips (NAME-web.av1.mp4, NAME-web.mp4, NAME-still.jpg), served at /media/. With
        null the pages load the clips from the branch media of the shale repository on GitHub.
      '';
    };
    url = lib.mkOption {
      type = lib.types.nullOr lib.types.str;
      default = null;
      example = "https://docs.example.org";
      description = "The public address of the site, for its canonical links and its sitemap. With null the pages name none.";
    };
    hostName = lib.mkOption {
      type = lib.types.str;
      default = "localhost";
      description = "The name of the nginx virtual host.";
    };
    listenAddress = lib.mkOption {
      type = lib.types.str;
      default = "127.0.0.1";
      description = "The address that nginx listens on for the site.";
    };
    port = lib.mkOption {
      type = lib.types.port;
      default = 8080;
      description = "The port that nginx listens on for the site.";
    };
    openFirewall = lib.mkOption {
      type = lib.types.bool;
      default = false;
      description = "Open `port` in the firewall.";
    };
  };

  config = lib.mkIf cfg.enable {
    services.nginx = {
      enable = true;
      virtualHosts.${cfg.hostName} = {
        inherit root;
        # mkDefault: a host with TLS sets its own list, with port 443.
        listen = lib.mkDefault [
          {
            addr = cfg.listenAddress;
            inherit (cfg) port;
          }
        ];
        # absolute_redirect off: /demos goes to /demos/ on the same address, also behind a proxy or another port.
        extraConfig = ''
          error_page 404 /404.html;
          absolute_redirect off;
        '';
        # Hashed names: they never change.
        locations."/_astro/".extraConfig =
          ''add_header Cache-Control "public, max-age=31536000, immutable";'';
        # A clip keeps its name when it is recorded again, so a week, not forever. nginx answers range requests itself.
        locations."/media/" = {
          alias = lib.mkIf (cfg.media != null) "${cfg.media}/";
          extraConfig = ''add_header Cache-Control "public, max-age=604800";'';
        };
      };
    };
    networking.firewall.allowedTCPPorts = lib.mkIf cfg.openFirewall [ cfg.port ];
  };
}
