#!/usr/bin/env bash
# Usage: scripts/install-deps.sh [--dry-run]
# Installs what the build and the tests need, and what a session needs. Prints the optional packages.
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
	libxkbcommon libinput pixman cairo pango fontconfig freetype2 luajit yyjson
	libglvnd mesa libdrm seatd libdisplay-info hwdata libliftoff lcms2
	vulkan-icd-loader glslang
	libxcb xcb-util-wm xcb-util-errors
	python python-pillow
)
# Session: message bus, X11 programs, file dialogs and screen share, admin prompts.
pacman_runtime=(
	dbus xorg-xwayland xdg-desktop-portal xdg-desktop-portal-wlr xdg-desktop-portal-gtk
	pipewire wireplumber polkit
)

apt_pkgs=(
	build-essential ca-certificates git meson ninja-build pkg-config cmake
	libwlroots-0.20-dev libscenefx-0.5-dev
	libwayland-dev libwayland-bin wayland-protocols
	libxkbcommon-dev libinput-dev libpixman-1-dev libcairo2-dev libpango1.0-dev
	libfontconfig-dev libfreetype-dev libluajit-5.1-dev libyyjson-dev
	libgles-dev libegl-dev libgbm-dev libdrm-dev libseat-dev libudev-dev
	libdisplay-info-dev hwdata libliftoff-dev liblcms2-dev libvulkan-dev glslang-tools
	libxcb1-dev libxcb-composite0-dev libxcb-ewmh-dev libxcb-icccm4-dev
	libxcb-render0-dev libxcb-res0-dev libxcb-xfixes0-dev libxcb-xinput-dev
	libxcb-errors-dev
	python3 python3-pil
)
apt_runtime=(
	dbus-user-session xwayland xdg-desktop-portal xdg-desktop-portal-wlr xdg-desktop-portal-gtk
	pipewire wireplumber polkitd
)

# The same names in pacman and apt.
print_optional() {
	cat <<-'END'
		Optional, not installed by this script:
		  gnome-keyring   programs store passwords (browsers, mail, git)
		  slurp           choose the monitor for a screen share with the mouse
		  xdg-utils       programs open links and files in your default program
		  xdg-user-dirs   names of the Pictures, Downloads and other folders
	END
}

install_pacman() {
	# pacman -T honours "provides", so e.g. mesa-git already satisfies mesa.
	local missing
	missing=$(pacman -T "${pacman_pkgs[@]}" "${pacman_runtime[@]}" || true)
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
	for pkg in "${apt_pkgs[@]}" "${apt_runtime[@]}"; do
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
print_optional
