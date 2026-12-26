# SPDX-License-Identifier: BSD-2-Clause
# The site: the docs, the demos and the comparison (site/sync.mjs, Astro Starlight). `media` is a folder of clips, copied to
# /media/; without it the pages load the clips from the branch media on GitHub (site/src/media.ts). `localMedia` alone makes
# the pages load them from /media/ of the same host, for a server that serves the clips itself (nix/site-module.nix).
# `url` and `base` say where the site is served: by default under /shale of docs.omega24.dev; the NixOS module sets / .
{
  lib,
  buildNpmPackage,
  media ? null,
  localMedia ? media != null,
  url ? "https://docs.omega24.dev",
  base ? "/shale",
}:
buildNpmPackage {
  pname = "shale-site";
  version = "0.1.0-rc.3";
  # The whole repo: sync.mjs checks that each link of the docs to a file of the repo has a target.
  src = lib.fileset.toSource {
    root = ./..;
    fileset = lib.fileset.difference ./.. (
      lib.fileset.unions (
        map lib.fileset.maybeMissing [
          ./node_modules
          ./dist
          ./.astro
          ./src/content/docs/docs
        ]
      )
    );
  };
  sourceRoot = "source/site";
  npmDepsHash = "sha256-vR4NdsmIjmPoOcNFMgE+P16/Cnh7FX0LEcbVc4bZAnI=";
  env = {
    ASTRO_TELEMETRY_DISABLED = "1";
    SITE_URL = url;
    SITE_BASE = base;
  }
  // lib.optionalAttrs localMedia { SITE_MEDIA = "1"; };
  # A build with media is one for the web: a missing clip or still fails it.
  preBuild =
    lib.optionalString (media != null) "node clips.mjs ${media}\n"
    + "node coverage.mjs && node sync.mjs";
  installPhase = ''
    cp -r dist $out
  ''
  # Only what the pages play: the masters (NAME.mp4, NAME.webp) stay out.
  + lib.optionalString (media != null) ''
    mkdir $out/media
    cp ${media}/*-web.mp4 ${media}/*-web.av1.mp4 ${media}/*-still.jpg $out/media/
  '';
}
