{
  description = "shale development environment";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];

      forAllSystems = f:
        nixpkgs.lib.genAttrs systems (system:
          f nixpkgs.legacyPackages.${system});

      # SceneFX 0.5 at the revision pinned in subprojects/scenefx.wrap.
      # nixpkgs only has 0.4.1, which lacks the API floor.
      scenefxFor = pkgs:
        (pkgs.scenefx.override { wlroots_0_19 = pkgs.wlroots_0_20; }).overrideAttrs
          (old: {
            version = "0.5.0";
            buildInputs = old.buildInputs ++ [ pkgs.lcms2 pkgs.libdisplay-info pkgs.libliftoff pkgs.hwdata pkgs.seatd pkgs.udev pkgs.libinput ];
            src = pkgs.fetchFromGitHub {
              owner = "wlrfx";
              repo = "scenefx";
              rev = "b96cb6c923b8bf721ad11fa2136fe070d9adc2dd";
              hash = "sha256-dmBb+d2YEFWAb0j28YHfBdioY1q2nB4WoaaLu3FhXjE=";
            };
          });

      shaleFor = pkgs:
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
            wlroots_0_20
            (scenefxFor pkgs)
          ];

          # meson.build probes SceneFX with pkg-config --cflags only. The
          # SceneFX header includes wlroots headers that this probe does not
          # see (and libdrm), so expose them to the compiler.
          env.NIX_CFLAGS_COMPILE = "-I${pkgs.wlroots_0_20}/include/wlroots-0.20 -I${pkgs.libdrm.dev}/include/libdrm";

          # Tests run in checks.unit.
          doCheck = false;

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

      apps = forAllSystems (pkgs: {
        default = {
          type = "app";
          program = "${shaleFor pkgs}/bin/shale";
        };
      });

      checks = forAllSystems (pkgs:
        let
          shale = shaleFor pkgs;
        in
        {
          build = shale;

          unit = shale.overrideAttrs (old: {
            pname = "shale-unit";
            doCheck = true;
            mesonCheckFlags = [ "--suite" "shale:unit" "--print-errorlogs" ];
          });

          format = pkgs.runCommand "shale-format-check"
            {
              nativeBuildInputs = [ pkgs.clang-tools ];
              src = pkgs.lib.cleanSource ./.;
            } ''
            cd $src
            clang-format --dry-run --Werror src/*.c src/*.h src/ipc/*.c src/ipc/*.h shalec/*.c test/*.c
            touch $out
          '';
        });

      devShells = forAllSystems (pkgs:
        let
          lib = pkgs.lib;
        in
        {
          default = pkgs.mkShell {
            strictDeps = true;
            hardeningDisable = [ "fortify" ];

            # Same SceneFX probe workaround as packages.default.
            env.NIX_CFLAGS_COMPILE = "-I${pkgs.wlroots_0_20}/include/wlroots-0.20 -I${pkgs.libdrm.dev}/include/libdrm";

            nativeBuildInputs = with pkgs; [
              clang-tools
              git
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
              glib
              hwdata
              libdisplay-info
              libdrm
              libgbm
              libGL
              libglvnd
              libinput
              libliftoff
              lcms2
              libxkbcommon
              luajit
              mesa
              pango
              pixman
              seatd
              udev
              wayland
              wayland-protocols
              wlroots_0_20
              (scenefxFor pkgs)
              libxcb
              libxcb-errors
              libxcb-wm
              libxcb-render-util
            ]
            ++ lib.optionals (pkgs ? xwayland) [
              pkgs.xwayland
            ];

            shellHook = ''
              export PKG_CONFIG_PATH="${pkgs.wayland-scanner.dev}/lib/pkgconfig:$PKG_CONFIG_PATH"
              export PKG_CONFIG_PATH_FOR_BUILD="${pkgs.wayland-scanner.dev}/lib/pkgconfig:$PKG_CONFIG_PATH_FOR_BUILD"
              export LIBGL_DRIVERS_PATH="${pkgs.mesa}/lib/dri"
              export GBM_BACKENDS_PATH="${pkgs.mesa}/lib/gbm"
              export __EGL_VENDOR_LIBRARY_FILENAMES="${pkgs.mesa}/share/glvnd/egl_vendor.d/50_mesa.json"
              echo "shale dev shell: ./dev build (uses build-nix/)"
            '';
          };
        });

      formatter = forAllSystems (pkgs: pkgs.nixpkgs-fmt);
    };
}
