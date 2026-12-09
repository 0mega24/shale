#!/usr/bin/env bash
# Usage: scripts/install-deps.sh [--dry-run]
set -euo pipefail

case "$#:${1:-}" in
	0:) dry_run=0 ;;
	1:--dry-run) dry_run=1 ;;
	*) echo "Usage: $0 [--dry-run]" >&2; exit 1 ;;
esac

run() {
	if ((dry_run)); then
		printf '+ %s\n' "$*"
	else
		"$@"
	fi
}

sudo=()
((EUID != 0)) && sudo=(sudo)

pacman_pkgs=(
	base-devel git meson ninja pkgconf
	wlroots0.20 scenefx0.5 wayland wayland-protocols wlr-protocols
	libxkbcommon libinput pixman cairo pango fontconfig freetype2 luajit
	libglvnd mesa libdrm seatd libdisplay-info hwdata libliftoff lcms2
	vulkan-icd-loader glslang
	libxcb xcb-util-wm xcb-util-errors xorg-xwayland
	python python-pillow
)

apt_pkgs=(
	build-essential ca-certificates git meson ninja-build pkg-config cmake
	libwlroots-0.20-dev libscenefx-0.5-dev
	libwayland-dev libwayland-bin wayland-protocols
	libxkbcommon-dev libinput-dev libpixman-1-dev libcairo2-dev libpango1.0-dev
	libfontconfig-dev libfreetype-dev libluajit-5.1-dev
	libgles-dev libegl-dev libgbm-dev libdrm-dev libseat-dev libudev-dev
	libdisplay-info-dev hwdata libliftoff-dev liblcms2-dev libvulkan-dev glslang-tools
	libxcb1-dev libxcb-composite0-dev libxcb-ewmh-dev libxcb-icccm4-dev
	libxcb-render0-dev libxcb-res0-dev libxcb-xfixes0-dev libxcb-xinput-dev
	libxcb-errors-dev xwayland
	python3 python3-pil
)

install_pacman() {
	# pacman -T honours "provides", so e.g. mesa-git already satisfies mesa.
	local missing
	missing=$(pacman -T "${pacman_pkgs[@]}" || true)
	if [[ -z $missing ]]; then
		echo "All pacman dependencies are already installed."
		return
	fi
	local available=() pkg
	for pkg in $missing; do
		if pacman -Si "$pkg" >/dev/null 2>&1; then
			available+=("$pkg")
		else
			echo "Package unavailable: $pkg (Meson will use a wrap if provided)."
		fi
	done
	if ((${#available[@]})); then run "${sudo[@]}" pacman -S --needed "${available[@]}"; fi
}

install_apt() {
	run "${sudo[@]}" apt-get update
	local available=() pkg
	for pkg in "${apt_pkgs[@]}"; do
		if apt-cache show "$pkg" >/dev/null 2>&1; then
			available+=("$pkg")
		else
			echo "Package unavailable: $pkg (Meson will use a wrap if provided)."
		fi
	done
	run "${sudo[@]}" apt-get install -y --no-install-recommends "${available[@]}"
}

if command -v pacman >/dev/null 2>&1; then
	install_pacman
elif command -v apt-get >/dev/null 2>&1; then
	install_apt
else
	echo "Unsupported package manager: install the dependencies listed in meson.build manually." >&2
	exit 1
fi
