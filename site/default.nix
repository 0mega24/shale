# SPDX-License-Identifier: BSD-2-Clause
# The site: the docs, the demos and the comparison (site/sync.mjs, Astro Starlight). `media` is a folder of clips, served at
# /media/; without it the pages load the clips from the branch media on GitHub (site/src/media.ts).
{
  lib,
  buildNpmPackage,
  media ? null,
}:
buildNpmPackage {
  pname = "shale-site";
  version = "0.1.0-rc.2";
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
  npmDepsHash = "sha256-DVzxeRXoY3nFWfeG9psJ0HTIJSW+nqI9hikYUSyILTk=";
  env = {
    ASTRO_TELEMETRY_DISABLED = "1";
  }
  // lib.optionalAttrs (media != null) { SITE_MEDIA = "1"; };
  preBuild = "node coverage.mjs && node sync.mjs";
  installPhase = ''
    cp -r dist $out
  ''
  # Only what the pages play: the masters (NAME.mp4, NAME.webp) stay out.
  + lib.optionalString (media != null) ''
    mkdir $out/media
    cp ${media}/*-web.mp4 ${media}/*-web.av1.mp4 ${media}/*-still.jpg $out/media/
  '';
}
