#!/bin/sh
# shale-ggm: shale --check-config runs the real loader without a session, names file and line of
# every error, and runs nothing that the config asks for.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
FAILURES=0
. "$SCRIPT_DIR/contract/lib.sh"

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT INT TERM
mkdir -p "$tmp/shale" "$tmp/runtime"
init="$tmp/shale/init.lua"

# check <args...>: sets out and status. No display and no runtime directory, as in a Nix build.
check() {
	out=$(env -u WAYLAND_DISPLAY -u DISPLAY -u XDG_RUNTIME_DIR XDG_CONFIG_HOME="$tmp" \
		timeout 10 "$SHALE_BIN" --check-config "$@" 2>&1)
	status=$?
}

check "$SCRIPT_DIR/../contrib/reference-config.lua"
[ "$status" -eq 0 ] && [ -z "$out" ] || fail "reference-config.lua: exit $status, '$out'"

# expect_error <case> <init.lua text> <pattern of the one error line>
expect_error() {
	printf '%b' "$2" >"$init"
	check "$tmp/shale"
	[ "$status" -eq 1 ] || fail "$1: expected exit 1, got $status"
	# libxkbcommon adds lines of its own about a layout that it cannot find.
	[ "$(printf '%s\n' "$out" | grep -c '\.lua:')" -eq 1 ] || fail "$1: expected one line, got '$out'"
	printf '%s\n' "$out" | grep -q "$3" || fail "$1: expected '$3', got '$out'"
}
printf 'local ok = 1\nerror("broken module")\n' >"$tmp/shale/broken.lua"
expect_error "unknown key" '\nconfig("no_such.key", 1)\n' "init.lua:2: .*no_such.key"
expect_error "wrong type" 'config{border_width = "wide"}\n' "init.lua:1: .*border_width"
expect_error "syntax error" '\n\nthis is not lua\n' "init.lua:3: "
expect_error "module error" 'require("broken")\n' "broken.lua:2: broken module"
expect_error "keymap" 'config("keyboard.layout", "nosuchlayout")\n' "init.lua:1: .*nosuchlayout"
expect_error "endless loop" 'while true do end\n' "init.lua:1: .*exceeded 2 s"

# Every error has its own line, also above the 32 that wm -d keeps.
printf 'for i = 1, 40 do config("no_such." .. i, 1) end\n' >"$init"
check "$init"
[ "$status" -eq 1 ] && [ "$(printf '%s\n' "$out" | grep -c 'init.lua:1: ')" -eq 40 ] ||
	fail "40 errors: exit $status, $(printf '%s\n' "$out" | grep -c .) lines"

# Nothing runs, and a name that needs a real output is no error. The default path is checked
# when none is given.
cat >"$init" <<-EOF
	autostart("touch $tmp/ran-autostart")
	idle({{timeout_ms = 0, action = "touch $tmp/ran-idle"}})
	os.execute("touch $tmp/ran-execute")
	local p = io.popen("touch $tmp/ran-popen; echo host")
	local host = p:read("*l") or "none"
	p:close()
	bind("super+F9", "echo " .. host)
	config_for("DP-1", "window_gap", 4)
	assert(#shale.monitors() == 0)
EOF
check
[ "$status" -eq 0 ] && [ -z "$out" ] || fail "side effects: exit $status, '$out'"
XDG_RUNTIME_DIR="$tmp/runtime" timeout 10 "$SHALE_BIN" --check-config "$tmp/shale" ||
	fail "side effects: failed with a runtime directory"
for f in "$tmp"/ran-* "$tmp"/runtime/*; do
	[ -e "$f" ] && fail "the check left $f"
done

# A given path must exist; there is no fallback to the built-in config.
for path in "$tmp/none" "$tmp/none/init.lua" "$tmp/runtime"; do
	check "$path"
	[ "$status" -eq 1 ] || fail "missing $path: expected exit 1, got $status"
	case "$out" in *"$path"*) ;; *) fail "missing $path is not named: '$out'" ;; esac
done
check "$tmp/shale" stray
[ "$status" -eq 2 ] || fail "second argument: expected exit 2, got $status"
"$SHALE_BIN" --help | grep -q -- --check-config || fail "--help does not list --check-config"

finish contract_check_config
