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
    in
    {
      devShells = forAllSystems (pkgs:
        let
          lib = pkgs.lib;
        in
        {
          default = pkgs.mkShell {
            strictDeps = true;
            hardeningDisable = [ "fortify" ];

            nativeBuildInputs = with pkgs; [
              clang-tools
              git
              meson
              ninja
              pkg-config
              wayland-scanner
            ];

            buildInputs = with pkgs; [
              cairo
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
              mesa
              pango
              pixman
              seatd
              udev
              wayland
              wayland-protocols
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
              echo "shale dev shell: meson setup build-nix && meson compile -C build-nix"
            '';
          };
        });

      formatter = forAllSystems (pkgs: pkgs.nixpkgs-fmt);
    };
}
