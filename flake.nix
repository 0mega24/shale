# SPDX-License-Identifier: BSD-2-Clause
{
  description = "shale development environment";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs, ... }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];

      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});

      # wlroots drops a client whose buffer size is not a multiple of its buffer scale. With a
      # viewport the scale has no effect on the size, and gpui apps (Zed, Herdr) set both at a
      # fractional scale, so an odd-sized window ends them.
      wlrootsFor =
        pkgs:
        pkgs.wlroots_0_20.overrideAttrs (old: {
          patches = (old.patches or [ ]) ++ [ ./nix/wlroots-viewport-buffer-scale.patch ];
        });

      shaleFor =
        pkgs:
        pkgs.stdenv.mkDerivation {
          pname = "shale";
          version = "0.1.0-rc.3";
          src = pkgs.lib.cleanSource ./.;

          strictDeps = true;
          hardeningDisable = [ "fortify" ];

          # So that pkg-config finds the files of the build machine: wayland-scanner has wayland.xml.
          depsBuildBuild = [ pkgs.pkg-config ];

          nativeBuildInputs = with pkgs; [
            meson
            ninja
            pkg-config
            python3
            wayland-scanner
          ];

          buildInputs = with pkgs; [
            libdrm
            libinput
            libxcb
            libxcb-wm
            libxcb-errors
            libxcb-render-util
            libxkbcommon
            luajit
            pixman
            udev
            libGL
            wayland
            wayland-protocols
            wlr-protocols
            yyjson
            (wlrootsFor pkgs)
          ];

          # Tests run in checks.unit.
          doCheck = false;

          passthru.providedSessions = [ "shale" ];

          meta = {
            description = "BSP tiling Wayland compositor on wlroots";
            license = pkgs.lib.licenses.bsd2;
            mainProgram = "shale";
            platforms = pkgs.lib.platforms.linux;
          };
        };
    in
    {
      packages = forAllSystems (pkgs: rec {
        shale = shaleFor pkgs;
        default = shale;
        # The docs and demos site: make site. `docs` as in the other repos, whose docs host builds <flake>#docs.
        docs = pkgs.callPackage ./site { };
      });

      nixosModules.default = import ./nix/module.nix self;
      # A web server for the docs site, apart from the compositor.
      nixosModules.site = import ./nix/site-module.nix self;
      homeManagerModules.default = import ./nix/home-module.nix self;

      apps = forAllSystems (pkgs: {
        default = {
          type = "app";
          program = "${shaleFor pkgs}/bin/shale";
        };
      });

      checks = forAllSystems (
        pkgs:
        let
          shale = shaleFor pkgs;
        in
        {
          build = shale;

          unit = shale.overrideAttrs {
            pname = "shale-unit";
            doCheck = true;
            nativeCheckInputs = [
              pkgs.util-linux # test/support/isolate.sh
              pkgs.gitMinimal # test/tools/ci_gates.py and release.sh
            ];
            # The sandbox has no /usr/bin/env for the script tests.
            postPatch = "patchShebangs test scripts";
            mesonCheckFlags = [
              "--suite"
              "shale:unit"
              "--suite"
              "shale:tools"
              "--print-errorlogs"
            ];
          };

          config = import ./nix/config-test.nix { inherit pkgs self; };

          nixos = pkgs.testers.runNixOSTest (import ./nix/login-test.nix self.nixosModules.default);
          site = pkgs.testers.runNixOSTest (import ./nix/site-test.nix self.nixosModules.site);
          # The site as published, under /shale: its coverage, link and media path checks run in the build.
          docs = self.packages.${pkgs.stdenv.hostPlatform.system}.docs;
        }
      );

      devShells = forAllSystems (pkgs: {
        # Node for the site (make site-dev), apart from the C tools.
        site = pkgs.mkShell { packages = [ pkgs.nodejs ]; };

        default = pkgs.mkShell {
          # The package's build inputs, so the shell and the package cannot drift. Those of wlroots
          # are for the release build, which compiles it from the wrap.
          inputsFrom = [
            (shaleFor pkgs)
            (wlrootsFor pkgs)
          ];
          # mkShell drops what inputsFrom names, so the debug build needs wlroots here again.
          buildInputs = [ (wlrootsFor pkgs) ];

          strictDeps = true;
          # strictoverflow is -fno-strict-overflow: with it the sanitizer sees no signed overflow.
          hardeningDisable = [
            "fortify"
            "strictoverflow"
          ];
          depsBuildBuild = [ pkgs.pkg-config ]; # inputsFrom leaves these out

          packages = with pkgs; [
            actionlint
            ccache # scripts/ci-shell.sh
            clang-tools
            cppcheck
            deadnix
            gcovr
            git
            grim
            include-what-you-use
            nixfmt
            ruff
            shellcheck
            statix
            typos
            xdotool
            xprop
            zizmor
            # Pillow: scripts/pictures.py.
            # lizard: function complexity and copies (make complexity, make dupes).
            (python3.withPackages (ps: [
              ps.lizard
              ps.pillow
            ]))
            # Headless contracts: the software renderer and the X11 server.
            mesa
            xwayland
          ];

          shellHook = ''
            export LIBGL_DRIVERS_PATH="${pkgs.mesa}/lib/dri"
            export GBM_BACKENDS_PATH="${pkgs.mesa}/lib/gbm"
            export __EGL_VENDOR_LIBRARY_FILENAMES="${pkgs.mesa}/share/glvnd/egl_vendor.d/50_mesa.json"
          '';
        };
      });

      formatter = forAllSystems (pkgs: pkgs.nixfmt);
    };
}
