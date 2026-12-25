// SPDX-License-Identifier: BSD-2-Clause
/* The words before the renaming of 2026-12-24, only for the errors: none of them works. */
#include <string.h>

#include "ipc.h"

#define NOW(place, old, new) {place, old, ": it is " new " now"}

static const struct {
	const char *place, *old, *hint;
} renamed[] = {
    NOW("setting", "layout.mode", "layout.default"),
    NOW("setting", "scroll.width", "columns.width"),
    NOW("setting", "scroll.widths", "columns.widths"),
    NOW("setting", "window_gap", "outer_gap"),
    NOW("setting", "window_gap_inner", "inner_gap"),
    NOW("setting", "normal_border_color", "unfocused_border_color"),
    NOW("setting", "locked_border_color", "protected_border_color"),
    NOW("setting", "presel_feedback_color", "preselect.color"),
    NOW("setting", "presel_feedback_fill_alpha", "preselect.fill_alpha"),
    NOW("setting", "pointer_modifier", "pointer.modifier"),
    NOW("setting", "pointer_action1", "pointer.left_drag"),
    NOW("setting", "pointer_action2", "pointer.middle_drag"),
    NOW("setting", "pointer_action3", "pointer.right_drag"),
    NOW("setting", "pointer_move_preview_color", "drop_preview.color"),
    NOW("setting", "pointer_move_preview_fill_alpha", "drop_preview.fill_alpha"),
    NOW("setting", "pointer_move_preview_empty_fill_alpha", "drop_preview.empty_fill_alpha"),
    NOW("setting", "pointer_move_preview_empty_scale", "drop_preview.empty_scale"),
    NOW("setting", "pointer_move_preview_fade_duration_ms", "drop_preview.fade_duration_ms"),
    NOW("setting", "pointer_move_preview_duration_ms", "drop_preview.duration_ms"),
    NOW("setting", "scratch.width_ratio", "scratchpad.width_ratio"),
    NOW("setting", "scratch.height_ratio", "scratchpad.height_ratio"),
    NOW("setting", "scratchpad.profile_", "scratchpad.command.NAME"),
    NOW("setting", "gestures.follow", "gestures.follow_fingers"),
    NOW("setting", "input.tablet_output", "input.tablet_monitor"),
    NOW("setting", "animation.workspace", "animation.workspace_change"),
    NOW("setting", "overview.arrangement", "overview.style"),
    NOW("setting", "overview.subspace_gap", "overview.workspace_gap"),
    NOW("setting", "overview.subspace_label_height", "overview.workspace_label_height"),
    NOW("setting", "overview.focus_follows_mouse", "overview.select_on_hover"),
    NOW("setting", "overview.switch_release_key", "overview.switcher_release_key"),
    NOW("setting", "overview.max_preview_scale", "overview.max_card_scale"),
    NOW("setting", "preview.max_fps", "overview.card_fps"),
    NOW("setting", "dim_inactive.default", "dim_unfocused.strength"),
    NOW("setting", "dim_inactive.unfocused_color", "dim_unfocused.color"),
    NOW("setting", "dim_inactive.urgent_color", "dim_unfocused.urgent_color"),
    NOW("setting", "dim_inactive.fade_ms", "dim_unfocused.fade_ms"),
    NOW("setting", "idle.fade_duration_ms", "idle.fade_ms"),
    NOW("setting", "idle.power_fade_duration_ms", "idle.power_fade_ms"),
    NOW("rule", "layer", "level"),
    NOW("rule", "locked", "protected"),
    NOW("rule", "hidden", "minimized"),
    NOW("rule", "follow", "go_to_window"),
    NOW("rule", "focus", "x11_popup_focus"),
    NOW("rule", "capture", "private, with \"hide\" or \"black\""),
    NOW("rule", "dim_inactive", "dim_unfocused"),
    NOW("rule", "normal_border_color", "unfocused_border_color"),
    NOW("rule", "locked_border_color", "protected_border_color"),
    NOW("state", "scratch", "scratchpad"),
    NOW("layout", "tiled", "tree"),
    NOW("layout", "scroll", "columns"),
    NOW("overview.style", "rows", "windows"),
    NOW("overview.style", "switch", "switcher"),
    NOW("animation", "skippy", "quick"),
    NOW("window flag", "hidden", "minimized"),
    NOW("window flag", "locked", "protected"),
    NOW("filter", "hidden", "minimized"),
    NOW("filter", "locked", "protected"),
    NOW("filter", "leaf", "cell"),
    NOW("node", "--chord", "--pick-place"),
    NOW("node", "--insert-receptacle", "--insert-slot"),
    NOW("node", "--presel-dir", "--preselect"),
    NOW("node", "--presel-ratio", "--preselect-ratio"),
    NOW("node", "--layer", "--level"),
    NOW("subspace", "--add-void", "--add-spacer"),
    NOW("subspace", "--view", "--pan"),
    NOW("workspace", "--activate", "--show"),
    NOW("monitor", "--pos", "--position"),
    NOW("overview", "--mode", "--style"),
    NOW("monitor()", "pos", "position"),
    NOW("on()", "panel", "thumbnail"),
    NOW("on()", "move", "pick_place"),
};

/* One that ends in '_' is the start of a name. */
static bool is_old(const char *old, const char *word) {
	size_t length = strlen(old);
	return strncmp(old, word, old[length - 1] == '_' ? length : length + 1) == 0;
}

const char *ipc_renamed(const char *place, const char *word) {
	for (size_t i = 0; i < sizeof(renamed) / sizeof(renamed[0]); i++) {
		if (strcmp(renamed[i].place, place) == 0 && is_old(renamed[i].old, word)) {
			return renamed[i].hint;
		}
	}
	return "";
}
