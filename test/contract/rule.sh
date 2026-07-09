# rule subject: add/list/remove (storage only, no option validation yet).

"$SHALEC_BIN" rule -a Firefox state=floating || fail "rule -a failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*Firefox*) ;;
	*) fail "rule -l expected to contain 'Firefox', got '$out'" ;;
esac
"$SHALEC_BIN" rule -r all || fail "rule -r all failed"
out=$("$SHALEC_BIN" rule -l)
[ -z "$out" ] || fail "rule -l after 'rule -r all' expected empty, got '$out'"

# Option combinations: rule storage round-trips whatever option string it's
# given, since option validation/application is Phase 5 work
# (docs/phase-audit.md). Exercise the full documented option set at once.
"$SHALEC_BIN" rule -a "Alacritty:main:Term" desktop=web monitor=DP-1 \
	state=floating layer=above follow=on sticky=off hidden=off border=on \
	center=on opacity=0.8 corner=6 blur=on \
	|| fail "rule -a with the full documented option set failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*"Alacritty:main:Term"*"desktop=web"*"monitor=DP-1"*"state=floating"*"layer=above"*"follow=on"*"sticky=off"*"hidden=off"*"border=on"*"center=on"*"opacity=0.8"*"corner=6"*"blur=on"*) ;;
	*) fail "rule -l expected the full option set to round-trip, got '$out'" ;;
esac

"$SHALEC_BIN" rule -a Firefox state=scratch || fail "rule -a Firefox state=scratch failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*state=scratch*) ;;
	*) fail "rule -l expected 'state=scratch' to round-trip, got '$out'" ;;
esac

idx=$(printf '%s\n' "$out" | sed -n 's/^\([0-9][0-9]*\): Firefox .*/\1/p')
[ -n "$idx" ] || fail "could not parse the index of the just-added Firefox rule from '$out'"
"$SHALEC_BIN" rule -r "$idx" || fail "rule -r $idx (remove by index) failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*Firefox*) fail "rule -l still shows the removed Firefox rule, got '$out'" ;;
	*Alacritty*) ;;
	*) fail "rule -l expected the remaining Alacritty rule, got '$out'" ;;
esac

"$SHALEC_BIN" rule -r all || fail "rule -r all (final cleanup) failed"
out=$("$SHALEC_BIN" rule -l)
[ -z "$out" ] || fail "rule -l after final cleanup expected empty, got '$out'"
