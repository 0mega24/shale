#!/usr/bin/env bash
# Keep the consolidated user-surface reference mechanically complete. This
# checks names, not prose semantics; source review is still required when a
# value's type, range, or behavior changes.
set -euo pipefail

root=${1:-.}
doc="$root/.wiki/reference/configuration-and-features.md"
config_src="$root/src/config.c"
lua_src="$root/src/config_lua.c"
parse_src="$root/src/ipc/parse.c"
subscribe_src="$root/src/ipc/subscribe.c"

for path in "$doc" "$config_src" "$lua_src" "$parse_src" "$subscribe_src"; do
	if [[ ! -f $path ]]; then
		echo "user-surface-coverage: missing $path" >&2
		exit 2
	fi
done

missing=0

check_name() {
	local kind=$1
	local name=$2
	if ! grep -Fq -- "$name" "$doc"; then
		echo "user-surface-coverage: undocumented $kind '$name'" >&2
		missing=1
	fi
}

while IFS= read -r key; do
	check_name "config key" "$key"
done < <(
	awk '
		/static const struct default_kv defaults\[\] = \{/ { in_defaults = 1; next }
		in_defaults && /^};/ { exit }
		in_defaults { print }
	' "$config_src" |
		sed -n 's/^[[:space:]]*{"\([^"]*\)".*/\1/p'
)

while IFS= read -r api; do
	check_name "Lua global" "$api"
done < <(sed -n 's/.*lua_setglobal(L, "\([^"]*\)").*/\1/p' "$lua_src")

while IFS= read -r subject; do
	check_name "IPC subject" "$subject"
done < <(
	sed -n '/bool ipc_parse(/,$p' "$parse_src" |
		grep -o 'strcmp(subj, "[^"]*")' |
		sed 's/strcmp(subj, "\([^"]*\)")/\1/' |
		sort -u
)

while IFS= read -r event; do
	[[ $event == unknown ]] && continue
	check_name "IPC event" "$event"
done < <(
	sed -n '/const char \*ipc_event_type_name(/,/^}/p' "$subscribe_src" |
		sed -n 's/.*return "\([^"]*\)";.*/\1/p'
)

if (( missing != 0 )); then
	exit 1
fi

echo "user-surface-coverage: OK - defaults, Lua globals, IPC subjects, and events are documented"
