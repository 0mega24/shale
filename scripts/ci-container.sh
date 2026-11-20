#!/bin/sh
# Runs one CI command inside archlinux:base-devel (see .github/workflows/ci.yml).
# Installs the build dependencies, then runs the arguments in the checkout.
set -eu
pacman -Syu --noconfirm --needed \
	cairo clang gcc git grim libxkbcommon luajit meson ninja pango pixman \
	pkgconf python python-pillow wayland wayland-protocols wlroots0.20 \
	xorg-xwayland typos actionlint zizmor
# Same clang-format as the flake (nix develop); Arch ships a newer one.
# PyPI has no clang-tidy 21.1.8 wheel; 21.1.6 is the nearest 21.1 release.
python -m venv /opt/fmt
/opt/fmt/bin/pip install --quiet clang-format==21.1.8 clang-tidy==21.1.6
export PATH="/opt/fmt/bin:$PATH"
# The checkout belongs to the runner user, not to root in the container.
git config --global --add safe.directory "$PWD"
exec "$@"
