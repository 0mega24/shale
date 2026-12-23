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
      # fractional scale, so an odd-sized window ended them.
      wlrootsFor =
        pkgs:
        pkgs.wlroots_0_20.overrideAttrs (old: {
          patches = (old.patches or [ ]) ++ [ ./nix/wlroots-viewport-buffer-scale.patch ];
        });

      # SceneFX at the revision pinned in subprojects/scenefx.wrap. The nixpkgs 0.5 tag is
      # older than the API floor.
      scenefxFor =
        pkgs:
        (pkgs.scenefx.override { wlroots_0_20 = wlrootsFor pkgs; }).overrideAttrs {
          version = "0.5.0-b96cb6c";
          src = pkgs.fetchFromGitHub {
            owner = "wlrfx";
            repo = "scenefx";
            rev = "b96cb6c923b8bf721ad11fa2136fe070d9adc2dd";
            hash = "sha256-dmBb+d2YEFWAb0j28YHfBdioY1q2nB4WoaaLu3FhXjE=";
          };
        };

      # meson.build probes SceneFX with pkg-config --cflags only. The SceneFX header includes
      # wlroots and libdrm headers that this probe does not see, so expose them to the compiler.
      cflagsFor = pkgs: "-I${wlrootsFor pkgs}/include/wlroots-0.20 -I${pkgs.libdrm.dev}/include/libdrm";

      shaleFor =
        pkgs:
        pkgs.stdenv.mkDerivation {
          pname = "shale";
          version = "0.1.0";
          src = pkgs.lib.cleanSource ./.;

          strictDeps = true;
          hardeningDisable = [ "fortify" ];

          nativeBuildInputs = with pkgs; [
            meson
            ninja
            pkg-config
            python3
            wayland-scanner
          ];

          buildInputs = with pkgs; [
            cairo
            fontconfig
            freetype
            libdrm
            libinput
            libxcb
            libxcb-wm
            libxcb-errors
            libxcb-render-util
            libxkbcommon
            luajit
            pango
            pixman
            libGL
            wayland
            wayland-protocols
            wlr-protocols
            yyjson
            (wlrootsFor pkgs)
            (scenefxFor pkgs)
          ];

          env.NIX_CFLAGS_COMPILE = cflagsFor pkgs;

          # Tests run in checks.unit.
          doCheck = false;

          passthru.providedSessions = [ "shale" ];

          meta = {
            description = "BSP tiling Wayland compositor on wlroots and SceneFX";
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
      });

      nixosModules.default = import ./nix/module.nix self;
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
            nativeCheckInputs = [ pkgs.util-linux ]; # test/support/isolate.sh
            # The sandbox has no /usr/bin/env for the script tests.
            postPatch = "patchShebangs test scripts";
            mesonCheckFlags = [
              "--suite"
              "shale:unit"
              "--print-errorlogs"
            ];
          };

          config = import ./nix/config-test.nix { inherit pkgs self; };

          nixos = pkgs.testers.runNixOSTest (import ./nix/login-test.nix self.nixosModules.default);
        }
      );

      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          # The package's build inputs, so the shell and the package cannot drift. Those of wlroots
          # are for the release build, which compiles it from the wrap.
          inputsFrom = [
            (shaleFor pkgs)
            (wlrootsFor pkgs)
          ];
          # mkShell drops what inputsFrom names, so the debug build needs wlroots here again. wlroots
          # declares hwdata for the build machine only, where its pkg-config file is not found.
          buildInputs = [
            (wlrootsFor pkgs)
            pkgs.hwdata
          ];

          strictDeps = true;
          hardeningDisable = [ "fortify" ];
          env.NIX_CFLAGS_COMPILE = cflagsFor pkgs;

          packages = with pkgs; [
            actionlint
            clang-tools
            cppcheck
            deadnix
            gcovr
            git
            grim
            include-what-you-use
            nixfmt
            shellcheck
            slurp
            statix
            typos
            xdotool
            xprop
            zizmor
            # Pillow: the screenshot and X11 render contracts compare pixels.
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
            export PKG_CONFIG_PATH="${pkgs.wayland-scanner.dev}/lib/pkgconfig:$PKG_CONFIG_PATH"
            export PKG_CONFIG_PATH_FOR_BUILD="${pkgs.wayland-scanner.dev}/lib/pkgconfig:$PKG_CONFIG_PATH_FOR_BUILD"
            export LIBGL_DRIVERS_PATH="${pkgs.mesa}/lib/dri"
            export GBM_BACKENDS_PATH="${pkgs.mesa}/lib/gbm"
            export __EGL_VENDOR_LIBRARY_FILENAMES="${pkgs.mesa}/share/glvnd/egl_vendor.d/50_mesa.json"
          '';
        };
      });

      formatter = forAllSystems (pkgs: pkgs.nixfmt);
    };
}
