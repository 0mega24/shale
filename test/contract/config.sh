# config subject: runtime settings get/set and monitor/desktop scoped overrides.

out=$("$SHALEC_BIN" config border_width)
[ "$out" = "2" ] || fail "config border_width default expected '2', got '$out'"

"$SHALEC_BIN" config border_width 7 || fail "config border_width 7 failed"
out=$("$SHALEC_BIN" config border_width)
[ "$out" = "7" ] || fail "config border_width after set expected '7', got '$out'"

# Phase 4's hotkey chain timeout must be config-driven (CLAUDE.md's
# configurability mandate), not a hardcoded magic number in bindings.c.
out=$("$SHALEC_BIN" config bindings.chain_timeout_ms)
[ "$out" = "1000" ] || fail "config bindings.chain_timeout_ms default expected '1000', got '$out'"
"$SHALEC_BIN" config bindings.chain_timeout_ms 250 || fail "config bindings.chain_timeout_ms 250 failed"
out=$("$SHALEC_BIN" config bindings.chain_timeout_ms)
[ "$out" = "250" ] || fail "config bindings.chain_timeout_ms after set expected '250', got '$out'"
"$SHALEC_BIN" config bindings.chain_timeout_ms 1000 || fail "config bindings.chain_timeout_ms restore failed"

out=$("$SHALEC_BIN" config bindings.repeat_delay_ms)
# Keep the documented/source default: compositor keybind repeat is disabled.
[ "$out" = "0" ] || fail "config bindings.repeat_delay_ms default expected '0', got '$out'"
"$SHALEC_BIN" config bindings.repeat_delay_ms 300 || fail "config bindings.repeat_delay_ms 300 failed"
out=$("$SHALEC_BIN" config bindings.repeat_interval_ms)
[ "$out" = "40" ] || fail "config bindings.repeat_interval_ms default expected '40', got '$out'"
"$SHALEC_BIN" config bindings.repeat_interval_ms 50 || fail "config bindings.repeat_interval_ms 50 failed"
out=$("$SHALEC_BIN" config easymotion.keys)
[ "$out" = "abcdefghijklmnopqrstuvwxyz" ] || fail "config easymotion.keys default expected alphabet, got '$out'"
"$SHALEC_BIN" config easymotion.keys "asdfjkl;" || fail "config easymotion.keys set failed"
out=$("$SHALEC_BIN" config easymotion.font)
[ "$out" = "Sans Bold" ] || fail "config easymotion.font default expected 'Sans Bold', got '$out'"
"$SHALEC_BIN" config easymotion.font "monospace" || fail "config easymotion.font set failed"
out=$("$SHALEC_BIN" config easymotion.font_file)
[ "$out" = "" ] || fail "config easymotion.font_file default expected empty, got '$out'"
FONT_FILE=$(command -v fc-match >/dev/null 2>&1 && fc-match -f '%{file}' 2>/dev/null || true)
if [ -n "$FONT_FILE" ] && [ -f "$FONT_FILE" ]; then
	"$SHALEC_BIN" config easymotion.font_file "$FONT_FILE" \
		|| fail "config easymotion.font_file set to a real font failed"
	out=$("$SHALEC_BIN" config easymotion.font_file)
	[ "$out" = "$FONT_FILE" ] || fail "config easymotion.font_file readback expected '$FONT_FILE', got '$out'"
	"$SHALEC_BIN" easymotion >/dev/null 2>&1
	"$SHALEC_BIN" query -M >/dev/null \
		|| fail "server unresponsive after 'shalec easymotion' with a real easymotion.font_file"
else
	echo "skipping easymotion.font_file real-font check: fc-match unavailable" >&2
fi
"$SHALEC_BIN" config easymotion.font_file "/nonexistent/does-not-exist.ttf" \
	|| fail "config easymotion.font_file set to a bogus path failed"
"$SHALEC_BIN" easymotion >/dev/null 2>&1
"$SHALEC_BIN" query -M >/dev/null \
	|| fail "server unresponsive after 'shalec easymotion' with a bogus easymotion.font_file"
out=$("$SHALEC_BIN" config easymotion.font_size)
[ "$out" = "16" ] || fail "config easymotion.font_size default expected '16', got '$out'"
"$SHALEC_BIN" config easymotion.font_size 22 || fail "config easymotion.font_size set failed"
out=$("$SHALEC_BIN" config easymotion.background_color)
[ "$out" = "#0A0D0FE0" ] || fail "config easymotion.background_color default expected '#0A0D0FE0', got '$out'"
"$SHALEC_BIN" config easymotion.background_color "#202020CC" || fail "config easymotion.background_color set failed"
out=$("$SHALEC_BIN" config easymotion.text_color)
[ "$out" = "#FFFFFFFF" ] || fail "config easymotion.text_color default expected '#FFFFFFFF', got '$out'"
"$SHALEC_BIN" config easymotion.text_color "#FFCC00FF" || fail "config easymotion.text_color set failed"
out=$("$SHALEC_BIN" config layout.min_window_width)
[ "$out" = "80" ] || fail "config layout.min_window_width default expected '80', got '$out'"
"$SHALEC_BIN" config layout.min_window_width 120 || fail "config layout.min_window_width 120 failed"
out=$("$SHALEC_BIN" config layout.min_window_height)
[ "$out" = "60" ] || fail "config layout.min_window_height default expected '60', got '$out'"
"$SHALEC_BIN" config layout.min_window_height 90 || fail "config layout.min_window_height 90 failed"
out=$("$SHALEC_BIN" config layout.min_window_width_ratio)
[ "$out" = "0.10" ] || fail "config layout.min_window_width_ratio default expected '0.10', got '$out'"
"$SHALEC_BIN" config layout.min_window_width_ratio 0.15 || fail "config layout.min_window_width_ratio 0.15 failed"
out=$("$SHALEC_BIN" config layout.min_window_height_ratio)
[ "$out" = "0.10" ] || fail "config layout.min_window_height_ratio default expected '0.10', got '$out'"
"$SHALEC_BIN" config layout.min_window_height_ratio 0.20 || fail "config layout.min_window_height_ratio 0.20 failed"
out=$("$SHALEC_BIN" config session.vt_switching)
[ "$out" = "true" ] || fail "config session.vt_switching default expected 'true', got '$out'"
"$SHALEC_BIN" config session.vt_switching false || fail "config session.vt_switching false failed"
out=$("$SHALEC_BIN" config xwayland.enabled)
[ "$out" = "true" ] || fail "config xwayland.enabled default expected 'true', got '$out'"
"$SHALEC_BIN" config xwayland.enabled false || fail "config xwayland.enabled false failed"
out=$("$SHALEC_BIN" config xwayland.enabled)
[ "$out" = "false" ] || fail "config xwayland.enabled after set expected 'false', got '$out'"
"$SHALEC_BIN" config bindings.repeat_delay_ms 0 || fail "config bindings.repeat_delay_ms restore failed"
"$SHALEC_BIN" config bindings.repeat_interval_ms 40 || fail "config bindings.repeat_interval_ms restore failed"
"$SHALEC_BIN" config easymotion.keys "abcdefghijklmnopqrstuvwxyz" || fail "config easymotion.keys restore failed"
"$SHALEC_BIN" config easymotion.font "Sans Bold" || fail "config easymotion.font restore failed"
"$SHALEC_BIN" config easymotion.font_file "" || fail "config easymotion.font_file restore failed"
"$SHALEC_BIN" config easymotion.font_size 16 || fail "config easymotion.font_size restore failed"
"$SHALEC_BIN" config easymotion.background_color "#0A0D0FE0" || fail "config easymotion.background_color restore failed"
"$SHALEC_BIN" config easymotion.text_color "#FFFFFFFF" || fail "config easymotion.text_color restore failed"
"$SHALEC_BIN" config layout.min_window_width 80 || fail "config layout.min_window_width restore failed"
"$SHALEC_BIN" config layout.min_window_height 60 || fail "config layout.min_window_height restore failed"
"$SHALEC_BIN" config layout.min_window_width_ratio 0.10 || fail "config layout.min_window_width_ratio restore failed"
"$SHALEC_BIN" config layout.min_window_height_ratio 0.10 || fail "config layout.min_window_height_ratio restore failed"
"$SHALEC_BIN" config session.vt_switching true || fail "config session.vt_switching restore failed"
"$SHALEC_BIN" config xwayland.enabled true || fail "config xwayland.enabled restore failed"

# pointer_modifier/pointer_action1-3: config surface only, drag itself needs real input (see phase-audit.md).
out=$("$SHALEC_BIN" config pointer_modifier)
[ "$out" = "super" ] || fail "config pointer_modifier default expected 'super', got '$out'"
out=$("$SHALEC_BIN" config pointer_action1)
[ "$out" = "move" ] || fail "config pointer_action1 default expected 'move', got '$out'"
out=$("$SHALEC_BIN" config pointer_action2)
[ "$out" = "resize_side" ] || fail "config pointer_action2 default expected 'resize_side', got '$out'"
out=$("$SHALEC_BIN" config pointer_action3)
[ "$out" = "resize_corner" ] || fail "config pointer_action3 default expected 'resize_corner', got '$out'"
"$SHALEC_BIN" config pointer_action3 focus || fail "config pointer_action3 focus failed"
out=$("$SHALEC_BIN" config pointer_action3)
[ "$out" = "focus" ] || fail "config pointer_action3 after set expected 'focus', got '$out'"
"$SHALEC_BIN" config pointer_action3 resize_corner || fail "config pointer_action3 restore failed"

out=$("$SHALEC_BIN" config opacity.enabled)
[ "$out" = "true" ] || fail "config opacity.enabled default expected 'true', got '$out'"
"$SHALEC_BIN" config opacity.enabled false || fail "config opacity.enabled false failed"
out=$("$SHALEC_BIN" config opacity.enabled)
[ "$out" = "false" ] || fail "config opacity.enabled after set expected 'false', got '$out'"
"$SHALEC_BIN" config opacity.enabled true || fail "config opacity.enabled restore failed"
out=$("$SHALEC_BIN" config opacity.default)
[ "$out" = "1.0" ] || fail "config opacity.default default expected '1.0', got '$out'"
"$SHALEC_BIN" config opacity.default 0.85 || fail "config opacity.default 0.85 failed"
out=$("$SHALEC_BIN" config opacity.default)
[ "$out" = "0.85" ] || fail "config opacity.default after set expected '0.85', got '$out'"
"$SHALEC_BIN" config opacity.default 1.0 || fail "config opacity.default restore failed"
out=$("$SHALEC_BIN" config corner.radius)
[ "$out" = "0" ] || fail "config corner.radius default expected '0', got '$out'"
"$SHALEC_BIN" config corner.radius 8 || fail "config corner.radius 8 failed"
out=$("$SHALEC_BIN" config corner.radius)
[ "$out" = "8" ] || fail "config corner.radius after set expected '8', got '$out'"
"$SHALEC_BIN" config corner.radius 0 || fail "config corner.radius restore failed"
out=$("$SHALEC_BIN" config corner.sdf.enabled)
[ "$out" = "false" ] || fail "config corner.sdf.enabled default expected 'false', got '$out'"
"$SHALEC_BIN" config corner.sdf.enabled true || fail "config corner.sdf.enabled true failed"
out=$("$SHALEC_BIN" config corner.sdf.enabled)
[ "$out" = "true" ] || fail "config corner.sdf.enabled after set expected 'true', got '$out'"
"$SHALEC_BIN" config corner.sdf.enabled false || fail "config corner.sdf.enabled restore failed"
out=$("$SHALEC_BIN" config corner.mask_color)
[ "$out" = "#00000000" ] || fail "config corner.mask_color default expected '#00000000', got '$out'"
"$SHALEC_BIN" config corner.mask_color "#10182080" || fail "config corner.mask_color set failed"
out=$("$SHALEC_BIN" config corner.mask_color)
[ "$out" = "#10182080" ] || fail "config corner.mask_color after set expected '#10182080', got '$out'"
"$SHALEC_BIN" config corner.mask_color "#00000000" || fail "config corner.mask_color restore failed"
out=$("$SHALEC_BIN" config blur.enabled)
[ "$out" = "false" ] || fail "config blur.enabled default expected 'false', got '$out'"
"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled true failed"
out=$("$SHALEC_BIN" config blur.enabled)
[ "$out" = "true" ] || fail "config blur.enabled after set expected 'true', got '$out'"
"$SHALEC_BIN" config blur.enabled false || fail "config blur.enabled restore failed"
out=$("$SHALEC_BIN" config blur.strength)
[ "$out" = "0" ] || fail "config blur.strength default expected '0', got '$out'"
"$SHALEC_BIN" config blur.strength 7 || fail "config blur.strength 7 failed"
out=$("$SHALEC_BIN" config blur.strength)
[ "$out" = "7" ] || fail "config blur.strength after set expected '7', got '$out'"
"$SHALEC_BIN" config blur.strength 0 || fail "config blur.strength restore failed"
out=$("$SHALEC_BIN" config blur.exclude)
[ "$out" = "" ] || fail "config blur.exclude default expected empty, got '$out'"
"$SHALEC_BIN" config blur.exclude "app_id=NoBlur" || fail "config blur.exclude set failed"
out=$("$SHALEC_BIN" config blur.exclude)
[ "$out" = "app_id=NoBlur" ] || fail "config blur.exclude after set expected 'app_id=NoBlur', got '$out'"
"$SHALEC_BIN" config blur.exclude "" || fail "config blur.exclude restore failed"
out=$("$SHALEC_BIN" config floating.width_ratio)
[ "$out" = "0.5" ] || fail "config floating.width_ratio default expected '0.5', got '$out'"
"$SHALEC_BIN" config floating.width_ratio 0.4 || fail "config floating.width_ratio 0.4 failed"
out=$("$SHALEC_BIN" config floating.width_ratio)
[ "$out" = "0.4" ] || fail "config floating.width_ratio after set expected '0.4', got '$out'"
"$SHALEC_BIN" config floating.width_ratio 0.5 || fail "config floating.width_ratio restore failed"
out=$("$SHALEC_BIN" config floating.height_ratio)
[ "$out" = "0.6" ] || fail "config floating.height_ratio default expected '0.6', got '$out'"
"$SHALEC_BIN" config floating.height_ratio 0.5 || fail "config floating.height_ratio 0.5 failed"
out=$("$SHALEC_BIN" config floating.height_ratio)
[ "$out" = "0.5" ] || fail "config floating.height_ratio after set expected '0.5', got '$out'"
"$SHALEC_BIN" config floating.height_ratio 0.6 || fail "config floating.height_ratio restore failed"
for key in animation.window_open animation.window_close animation.move animation.resize animation.workspace; do
	out=$("$SHALEC_BIN" config "$key")
	[ "$out" = "0" ] || fail "config $key default expected '0', got '$out'"
	"$SHALEC_BIN" config "$key" 125 || fail "config $key 125 failed"
	out=$("$SHALEC_BIN" config "$key")
	[ "$out" = "125" ] || fail "config $key after set expected '125', got '$out'"
	"$SHALEC_BIN" config "$key" 0 || fail "config $key restore failed"
done

out=$("$SHALEC_BIN" config -m focused border_width)
[ "$out" = "7" ] || fail "config -m focused border_width expected inherited '7', got '$out'"
"$SHALEC_BIN" config -m focused border_width 9 || fail "config -m focused border_width 9 failed"
out=$("$SHALEC_BIN" config -m focused border_width)
[ "$out" = "9" ] || fail "config -m focused border_width after set expected '9', got '$out'"
out=$("$SHALEC_BIN" config border_width)
[ "$out" = "7" ] || fail "global config border_width should remain '7' after monitor scoped set, got '$out'"

out=$("$SHALEC_BIN" config -d focused border_width)
[ "$out" = "9" ] || fail "config -d focused border_width expected inherited monitor '9', got '$out'"
"$SHALEC_BIN" config -d focused border_width 11 || fail "config -d focused border_width 11 failed"
out=$("$SHALEC_BIN" config -d focused border_width)
[ "$out" = "11" ] || fail "config -d focused border_width after set expected '11', got '$out'"
out=$("$SHALEC_BIN" config -m focused border_width)
[ "$out" = "9" ] || fail "monitor scoped config should remain '9' after desktop scoped set, got '$out'"

EXPECT_FAIL_CONTAINS="cannot be scoped"
expect_fail "xwayland scoped config set" "$SHALEC_BIN" config -m focused xwayland.enabled false

# shale-bf9.7: one typed schema checks every write. A bad key or value fails and changes nothing.
"$SHALEC_BIN" config border_width 7 || fail "config border_width 7 failed"
for bad in "no_such.key 5" "border_width banana" "border_width 5px" "split_ratio nan" \
	"split_ratio 0.5x" "blur.enabled maybe" "focused_border_color #12345" \
	"bsp.overflow_policy tile" "foo:border_width 5"; do
	# shellcheck disable=SC2086 # each case is key and value
	EXPECT_FAIL_CONTAINS="" expect_fail "config $bad" "$SHALEC_BIN" config $bad
done
out=$("$SHALEC_BIN" config border_width)
[ "$out" = "7" ] || fail "config border_width changed by a rejected write: '$out'"
"$SHALEC_BIN" config no_such.key >/dev/null 2>&1 && fail "config no_such.key exists after a rejected write"
EXPECT_FAIL_CONTAINS="" expect_fail "config -m focused border_width wide" "$SHALEC_BIN" config -m focused border_width wide
EXPECT_FAIL_CONTAINS="" expect_fail "config -m focused no_such.key 5" "$SHALEC_BIN" config -m focused no_such.key 5
# The bare key (126 bytes) fits, but the scoped key does not fit config_set's limit.
long_key="animation.layer.$(printf '%0110d' 0 | tr 0 a)"
for scope in "-m focused" "-d focused"; do
	# shellcheck disable=SC2086 # scope is flag and selector
	EXPECT_FAIL_CONTAINS="" expect_fail "config $scope over-limit key" "$SHALEC_BIN" config $scope "$long_key" x
done
