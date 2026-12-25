// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shale.h"

/* Value types of the schema below. Numbers and booleans may be empty: the getters then use
 * their fallback. */
enum config_type {
	CONFIG_STRING,
	CONFIG_LIST, /* names with ';' between them: a vendor can have a comma in its name */
	CONFIG_INT,
	CONFIG_DOUBLE,
	CONFIG_BOOL,
	CONFIG_COLOR, /* #RRGGBB or #RRGGBBAA */
	CONFIG_COLOR_OR_NONE,
	CONFIG_COLORS,	    /* 1 to 8 colors with ',' between them, and then an angle: 45deg */
	CONFIG_CURSOR_SIZE, /* integer 8 to 256 */
	CONFIG_CURVE,	    /* an animation curve, or empty */
	CONFIG_BOOL_AUTO,   /* a boolean or "auto" */
	CONFIG_CHOICE,	    /* one word of its row in choices[] */
	CONFIG_SIZE,	    /* WIDTHxHEIGHT, each in px or % */
	CONFIG_POSITION,    /* X,Y, each in px or % */
	CONFIG_MAP_SIZE,    /* empty, "actual" or a size */
	CONFIG_WIDTHS,	    /* parts of a whole with spaces between them: 1/3 0.5 */
};

/* The one config schema: every key, its default and its type. Every write is checked here. */
struct default_kv {
	const char *key;
	const char *value;
	enum config_type type;
};

static const struct default_kv defaults[] = {
    {"border_width", "2", CONFIG_INT},
    {"keyboard.rules", "", CONFIG_STRING},
    {"keyboard.model", "", CONFIG_STRING},
    {"keyboard.layout", "", CONFIG_STRING},
    {"keyboard.variant", "", CONFIG_STRING},
    {"keyboard.options", "", CONFIG_STRING},
    {"keyboard.repeat_rate", "25", CONFIG_INT},
    {"keyboard.repeat_delay_ms", "600", CONFIG_INT},
    {"keyboard.numlock", "false", CONFIG_BOOL},
    {"input.monitor", "", CONFIG_STRING},
    {"input.map_keep_shape", "false", CONFIG_BOOL},
    {"input.map_size", "", CONFIG_MAP_SIZE},
    {"input.map_position", "50%,50%", CONFIG_POSITION},
    {"input.enabled", "true", CONFIG_BOOL},
    {"input.disable_with_mouse", "false", CONFIG_BOOL},
    {"input.tablet_monitor", "", CONFIG_STRING},
    {"input.tap_to_click", "true", CONFIG_BOOL},
    {"input.drag_lock", "", CONFIG_BOOL},
    {"gestures.follow_fingers", "false", CONFIG_BOOL},
    {"input.natural_scroll", "", CONFIG_BOOL},
    {"input.left_handed", "", CONFIG_BOOL},
    {"input.accel_speed", "", CONFIG_DOUBLE},
    {"input.accel_profile", "", CONFIG_CHOICE},
    {"input.scroll_method", "", CONFIG_CHOICE},
    {"input.scroll_speed", "1", CONFIG_DOUBLE},
    {"input.click_method", "", CONFIG_CHOICE},
    {"input.middle_emulation", "", CONFIG_BOOL},
    {"input.disable_while_typing", "", CONFIG_BOOL},
    {"render.allow_tearing", "false", CONFIG_BOOL},
    {"cursor.theme", "", CONFIG_STRING},
    {"cursor.size", "24", CONFIG_CURSOR_SIZE},
    {"zoom.max", "1", CONFIG_DOUBLE},
    {"zoom.duration_ms", "0", CONFIG_INT},
    {"zoom.curve", "ease-out", CONFIG_CURVE},
    {"zoom.follow", "edge", CONFIG_CHOICE},
    {"zoom.smoothing", "0", CONFIG_INT},
    {"underscan.top", "0", CONFIG_INT},
    {"underscan.right", "0", CONFIG_INT},
    {"underscan.bottom", "0", CONFIG_INT},
    {"underscan.left", "0", CONFIG_INT},
    {"tilt", "0", CONFIG_DOUBLE},
    {"hdr", "false", CONFIG_BOOL},
    {"sdr_brightness", "203", CONFIG_DOUBLE},
    {"outer_gap", "0", CONFIG_INT},
    {"inner_gap", "0", CONFIG_INT},
    {"split_ratio", "0.5", CONFIG_DOUBLE},
    {"borderless_monocle", "true", CONFIG_BOOL},
    {"gapless_monocle", "true", CONFIG_BOOL},
    {"focused_border_color", "#5CC4C4", CONFIG_COLORS},
    {"unfocused_border_color", "#2F4256", CONFIG_COLORS},
    {"urgent_border_color", "#E5533D", CONFIG_COLORS},
    {"marked_border_color", "", CONFIG_COLOR_OR_NONE},
    {"protected_border_color", "", CONFIG_COLOR_OR_NONE},
    {"sticky_border_color", "", CONFIG_COLOR_OR_NONE},
    {"floating_border_color", "", CONFIG_COLOR_OR_NONE},
    {"recording_border_color", "", CONFIG_COLOR_OR_NONE},
    {"private_border_color", "", CONFIG_COLOR_OR_NONE},
    {"keyboard_grabbed_border_color", "", CONFIG_COLOR_OR_NONE},
    {"maximized_border_color", "", CONFIG_COLOR_OR_NONE},
    {"keeps_awake_border_color", "", CONFIG_COLOR_OR_NONE},
    {"monitor_focused_border_color", "", CONFIG_COLOR_OR_NONE},
    {"unresponsive_border_color", "", CONFIG_COLOR_OR_NONE},
    {"border.fade_ms", "0", CONFIG_INT},
    {"border.turn_ms", "0", CONFIG_INT},
    {"preselect.color", "#5CC4C4", CONFIG_COLOR},
    {"preselect.fill_alpha", "0.12", CONFIG_DOUBLE},
    {"opacity.enabled", "true", CONFIG_BOOL},
    {"opacity.default", "1.0", CONFIG_DOUBLE},
    {"blur.enabled", "false", CONFIG_BOOL},
    {"blur.strength", "-1",
     CONFIG_DOUBLE}, /* -1 = unset, use full strength; 0-10 = explicit level */
    {"blur.xray", "false", CONFIG_BOOL},
    /* "wallpaper": tiled windows sample only the cached, preblurred
     * background (as SwayFX does), so neighbouring tiles never force a
     * per-frame re-blur.  "exact": also blur neighbours within reach. */
    {"blur.tiled_backdrop", "wallpaper", CONFIG_CHOICE},
    {"blur.ignore_transparent", "false", CONFIG_BOOL},
    {"blur.passes", "3", CONFIG_INT},
    {"blur.radius", "5", CONFIG_INT},
    {"blur.noise", "0.02", CONFIG_DOUBLE},
    {"blur.brightness", "0.9", CONFIG_DOUBLE},
    {"blur.contrast", "0.9", CONFIG_DOUBLE},
    {"blur.saturation", "1.1", CONFIG_DOUBLE},
    {"shadow.enabled", "false", CONFIG_BOOL},
    {"shadow.blur_sigma", "20", CONFIG_DOUBLE},
    {"shadow.offset_x", "0", CONFIG_INT},
    {"shadow.offset_y", "0", CONFIG_INT},
    {"shadow.color", "#0000007F", CONFIG_COLOR},
    {"dim_unfocused.strength", "0.0", CONFIG_DOUBLE},
    {"dim_unfocused.fade_ms", "0", CONFIG_INT},
    {"dim_unfocused.color", "#000000FF", CONFIG_COLOR},
    {"dim_unfocused.urgent_color", "#900000FF", CONFIG_COLOR},
    {"corner.radius", "0", CONFIG_INT},
    {"floating.width_ratio", "0.5", CONFIG_DOUBLE},
    {"floating.height_ratio", "0.6", CONFIG_DOUBLE},
    {"floating.snap", "false", CONFIG_BOOL},
    {"tabs.enabled", "false", CONFIG_BOOL},
    {"tabs.new_window", "join", CONFIG_CHOICE},
    {"tabs.height", "18", CONFIG_INT},
    {"tabs.drawn_by", "shale", CONFIG_CHOICE},
    {"tabs.focused_color", "", CONFIG_COLOR_OR_NONE},
    {"tabs.shown_color", "", CONFIG_COLOR_OR_NONE},
    {"tabs.hidden_color", "", CONFIG_COLOR_OR_NONE},
    {"tabs.urgent_color", "", CONFIG_COLOR_OR_NONE},
    {"animation.profile", "default", CONFIG_STRING},
    {"animation.workspace_change", "none", CONFIG_CHOICE},
    {"scratchpad.default", "", CONFIG_STRING},
    {"scratchpad.width_ratio", "0.5", CONFIG_DOUBLE},
    {"scratchpad.height_ratio", "0.5", CONFIG_DOUBLE},
    {"bindings.chain_timeout_ms", "1000", CONFIG_INT},
    {"bindings.repeat_delay_ms", "0", CONFIG_INT},
    {"bindings.repeat_interval_ms", "40", CONFIG_INT},
    {"navigation.cross_monitor", "false", CONFIG_BOOL},
    {"overview.style", "workspaces", CONFIG_CHOICE},
    {"overview.min_scale", "0.5", CONFIG_DOUBLE},
    {"overview.direction", "horizontal", CONFIG_CHOICE},
    {"overview.empty_workspaces", "false", CONFIG_BOOL},
    {"overview.filter", "all-workspaces", CONFIG_CHOICE},
    {"overview.animation", "quick", CONFIG_STRING},
    {"overview.blur", "false", CONFIG_BOOL},
    {"overview.select_on_hover", "true", CONFIG_BOOL},
    {"overview.switcher_release_key", "Super_L", CONFIG_STRING},
    {"overview.outer_gap", "32", CONFIG_INT},
    {"overview.inner_gap", "20", CONFIG_INT},
    {"overview.workspace_gap", "32", CONFIG_INT},
    {"overview.workspace_label_height", "40", CONFIG_INT},
    {"overview.max_card_scale", "1.0", CONFIG_DOUBLE},
    {"overview.dim_color", "#000000A0", CONFIG_COLOR},
    {"overview.selection_color", "#5CC4C4FF", CONFIG_COLOR},
    {"overview.selection_width", "4", CONFIG_INT},
    {"overview.card_fps", "30", CONFIG_INT},
    {"layout.default", "tree", CONFIG_STRING}, /* also the name in a layout() */
    {"columns.width", "0.5", CONFIG_DOUBLE},
    {"columns.widths", "1/3 1/2 2/3 1", CONFIG_WIDTHS},
    {"canvas.width", "0.5", CONFIG_DOUBLE},
    {"canvas.height", "1", CONFIG_DOUBLE},
    {"canvas.free_placement", "false", CONFIG_BOOL},
    {"layout.min_window_width", "80", CONFIG_INT},
    {"layout.min_window_height", "60", CONFIG_INT},
    {"layout.min_window_width_ratio", "0.10", CONFIG_DOUBLE},
    {"layout.min_window_height_ratio", "0.10", CONFIG_DOUBLE},
    {"layout.span", "false", CONFIG_BOOL},
    {"session.vt_switching", "true", CONFIG_BOOL},
    {"focus_follows_pointer", "false", CONFIG_BOOL},
    {"pointer_follows_focus", "false", CONFIG_BOOL},
    {"pointer_follows_monitor", "false", CONFIG_BOOL},
    {"pointer.modifier", "super", CONFIG_CHOICE},
    {"pointer.left_drag", "move", CONFIG_CHOICE},
    {"pointer.middle_drag", "resize_side", CONFIG_CHOICE},
    {"pointer.right_drag", "resize_corner", CONFIG_CHOICE},
    {"drop_preview.color", "#5CC4C4", CONFIG_COLOR},
    {"drop_preview.fill_alpha", "0.35", CONFIG_DOUBLE},
    {"drop_preview.empty_fill_alpha", "0.14", CONFIG_DOUBLE},
    {"drop_preview.empty_scale", "0.72", CONFIG_DOUBLE},
    {"drop_preview.fade_duration_ms", "100", CONFIG_INT},
    {"drop_preview.duration_ms", "120", CONFIG_INT},
    {"move_step", "20", CONFIG_INT},
    {"xwayland.enabled", "true", CONFIG_BOOL},
    {"monitor.primary", "", CONFIG_LIST},
    {"idle.dim_color", "#00000090", CONFIG_COLOR},
    {"idle.fade_ms", "500", CONFIG_INT},
    {"idle.power_fade_ms", "500", CONFIG_INT},
};

/* The number keys with a range of their own. Every other integer key takes 0 and up. */
static const struct number_range {
	const char *key;
	double min, max;
} ranges[] = {
    {"keyboard.repeat_rate", 0, 1000},
    {"keyboard.repeat_delay_ms", 0, 60000},
    {"input.accel_speed", -1, 1},
    {"input.scroll_speed", 0, 100},
    {"border_width", 0, 10000},
    {"border.fade_ms", 0, 10000},
    {"dim_unfocused.fade_ms", 0, 10000},
    {"border.turn_ms", 0, 600000},
    {"outer_gap", 0, 10000},
    {"inner_gap", 0, 10000},
    {"tabs.height", 0, 200},
    {"shadow.offset_x", -10000, 10000},
    {"shadow.offset_y", -10000, 10000},
    {"overview.card_fps", 1, 1000},
    {"zoom.max", 1, 8},
    {"columns.width", 0.05, 1},
    {"canvas.width", 0.05, 1},
    {"canvas.height", 0.05, 1},
    {"tilt", -5, 5},
    {"sdr_brightness", 80, 1000},
    {"move_step", 0, 10000},
    {"layout.min_window_width", 0, 10000},
    {"layout.min_window_height", 0, 10000},
    {"zoom.duration_ms", 0, 10000},
    {"zoom.smoothing", 0, 10000},
};

/* The keys that one monitor can have for itself, and those that one monitor or one workspace can.
 * Shale reads every other key only for all of it. scripts/gen-reference.py compares them with the
 * calls that read them, and with docs/settings.md. */
static const char monitor_keys[] =
    "underscan.top underscan.right underscan.bottom underscan.left tilt hdr "
    "sdr_brightness";

static const char workspace_keys[] =
    "border_width outer_gap inner_gap borderless_monocle gapless_monocle "
    "focused_border_color unfocused_border_color urgent_border_color "
    "marked_border_color protected_border_color sticky_border_color "
    "floating_border_color recording_border_color private_border_color "
    "keyboard_grabbed_border_color maximized_border_color keeps_awake_border_color "
    "monitor_focused_border_color unresponsive_border_color "
    "border.fade_ms border.turn_ms preselect.color "
    "preselect.fill_alpha render.allow_tearing opacity.enabled opacity.default "
    "blur.enabled blur.strength blur.xray blur.ignore_transparent shadow.enabled "
    "shadow.blur_sigma shadow.offset_x shadow.offset_y shadow.color "
    "dim_unfocused.strength dim_unfocused.fade_ms dim_unfocused.color "
    "dim_unfocused.urgent_color corner.radius floating.width_ratio "
    "floating.height_ratio floating.snap tabs.enabled tabs.new_window tabs.height "
    "tabs.drawn_by tabs.focused_color tabs.shown_color tabs.hidden_color "
    "tabs.urgent_color animation.profile scratchpad.width_ratio scratchpad.height_ratio "
    "navigation.cross_monitor layout.default layout.span layout.min_window_width "
    "layout.min_window_height layout.min_window_width_ratio "
    "layout.min_window_height_ratio columns.width columns.widths canvas.width "
    "canvas.height canvas.free_placement drop_preview.color drop_preview.fill_alpha "
    "drop_preview.empty_fill_alpha drop_preview.empty_scale "
    "drop_preview.fade_duration_ms drop_preview.duration_ms move_step";

/* The words of the settings and rule options that take one of a few, also for the Nix enums. */
static const struct choice {
	const char *key;
	const char *words;
} choices[] = {
    {"input.accel_profile", "adaptive flat"},
    {"zoom.follow", "edge center"},
    {"input.scroll_method", "none two_finger edge on_button_down"},
    {"input.click_method", "none button_areas clickfinger"},
    {"type", "keyboard pointer touchpad touch tablet tablet_pad switch"}, /* of input() */
    {"animation.workspace_change", "none fade slide"},
    {"blur.tiled_backdrop", "wallpaper exact"},
    {"tabs.new_window", "join beside"},
    {"tabs.drawn_by", "shale shell"},
    {"overview.style", "workspaces windows switcher"},
    {"overview.direction", "horizontal vertical"},
    {"overview.filter", "all-workspaces current-workspace current-app"},
    {"pointer.modifier", "super hyper mod4 alt mod1 ctrl control shift mod3 mod5"},
    {"pointer.left_drag", "move resize_side resize_corner focus none"},
    {"pointer.middle_drag", "move resize_side resize_corner focus none"},
    {"pointer.right_drag", "move resize_side resize_corner focus none"},
    {"state", "tiled floating fullscreen maximized scratchpad"},
    {"level", "below normal above"},
    {"private", "false hide black"},
    {"idle_inhibit", "off visible focus fullscreen"},
    {"activation", "focus urgent off"},
};

/* The options of a window or layer rule. */
static const struct rule_option {
	const char *key;
	enum config_type type;
} rule_options[] = {
    {"workspace", CONFIG_STRING},
    {"monitor", CONFIG_STRING},
    {"state", CONFIG_CHOICE},
    {"level", CONFIG_CHOICE},
    {"go_to_window", CONFIG_BOOL},
    {"x11_popup_focus", CONFIG_BOOL},
    {"sticky", CONFIG_BOOL},
    {"protected", CONFIG_BOOL},
    {"marked", CONFIG_BOOL},
    {"urgent", CONFIG_BOOL},
    {"minimized", CONFIG_BOOL},
    {"border", CONFIG_BOOL},
    {"private", CONFIG_CHOICE},
    {"size", CONFIG_SIZE},
    {"position", CONFIG_POSITION},
    {"idle_inhibit", CONFIG_CHOICE},
    {"activation", CONFIG_CHOICE},
    {"opacity", CONFIG_DOUBLE},
    {"corner", CONFIG_INT},
    {"blur", CONFIG_BOOL},
    {"blur_xray", CONFIG_BOOL_AUTO},
    {"blur_strength", CONFIG_DOUBLE},
    {"blur_ignore_transparent", CONFIG_BOOL},
    {"dim_unfocused", CONFIG_DOUBLE},
    {"animation", CONFIG_STRING},
    {"focused_border_color", CONFIG_COLORS},
    {"unfocused_border_color", CONFIG_COLORS},
    {"urgent_border_color", CONFIG_COLORS},
    {"marked_border_color", CONFIG_COLOR_OR_NONE},
    {"protected_border_color", CONFIG_COLOR_OR_NONE},
    {"sticky_border_color", CONFIG_COLOR_OR_NONE},
    {"floating_border_color", CONFIG_COLOR_OR_NONE},
    {"recording_border_color", CONFIG_COLOR_OR_NONE},
    {"private_border_color", CONFIG_COLOR_OR_NONE},
    {"keyboard_grabbed_border_color", CONFIG_COLOR_OR_NONE},
    {"maximized_border_color", CONFIG_COLOR_OR_NONE},
    {"keeps_awake_border_color", CONFIG_COLOR_OR_NONE},
    {"monitor_focused_border_color", CONFIG_COLOR_OR_NONE},
    {"unresponsive_border_color", CONFIG_COLOR_OR_NONE},
};

/* Keys with a name part chosen at runtime; their values are free text. */
static const char *const dynamic_prefixes[] = {"mirror.", "scratchpad.command.",
					       "animation.layer."};

const char *shale_config_default(const char *key) {
	for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++) {
		if (strcmp(defaults[i].key, key) == 0) {
			return defaults[i].value;
		}
	}
	return NULL;
}

static bool lookup_type(const char *key, enum config_type *type) {
	for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++) {
		if (strcmp(defaults[i].key, key) == 0) {
			*type = defaults[i].type;
			return true;
		}
	}
	for (size_t i = 0; i < sizeof(dynamic_prefixes) / sizeof(dynamic_prefixes[0]); i++) {
		size_t len = strlen(dynamic_prefixes[i]);
		if (strncmp(key, dynamic_prefixes[i], len) == 0 && key[len] != '\0') {
			*type = CONFIG_STRING;
			return true;
		}
	}
	return false;
}

/* The range of a number key, or NULL. */
static const struct number_range *lookup_range(const char *key, enum config_type type) {
	for (size_t i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++) {
		if (strcmp(ranges[i].key, key) == 0) {
			return &ranges[i];
		}
	}
	static const struct number_range natural = {"", 0, INT_MAX};
	return type == CONFIG_INT ? &natural : NULL;
}

bool shale_config_is_animation(const char *key) {
	return strcmp(key, "animation.profile") == 0 || strcmp(key, "overview.animation") == 0 ||
	       strncmp(key, "animation.layer.", 16) == 0;
}

bool shale_config_is_list(const char *key) {
	enum config_type type;
	return lookup_type(key, &type) && type == CONFIG_LIST;
}

bool shale_config_list_next(const char **list, char *name, size_t size) {
	if (*list == NULL) {
		return false;
	}
	const char *start = *list + strspn(*list, " ");
	size_t length = strcspn(start, ";");
	*list = start[length] == ';' ? start + length + 1 : NULL;
	while (length > 0 && start[length - 1] == ' ') {
		length--;
	}
	snprintf(name, size, "%.*s", (int)length, start);
	return true;
}

static bool is_hex_digits(const char *s, size_t n) {
	for (size_t i = 0; i < n; i++) {
		if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') ||
		      (s[i] >= 'A' && s[i] <= 'F'))) {
			return false;
		}
	}
	return true;
}

static bool is_color(const char *text, size_t length) {
	return text[0] == '#' && (length == 7 || length == 9) &&
	       is_hex_digits(text + 1, length - 1);
}

void shale_config_parse_color(const char *value, float out[4]) {
	out[3] = 1.0f;
	if (value == NULL || value[0] != '#' || strlen(value) < 7) {
		out[0] = out[1] = out[2] = 0.5f;
		return;
	}
	unsigned int r = 0, g = 0, b = 0, a = 255;
	sscanf(value + 1, "%2x%2x%2x%2x", &r, &g, &b, &a);
	out[0] = (float)r / 255.0f;
	out[1] = (float)g / 255.0f;
	out[2] = (float)b / 255.0f;
	out[3] = (float)a / 255.0f;
}

bool shale_config_parse_paint(const char *text, struct fx_paint *paint) {
	*paint = (struct fx_paint){0};
	for (const char *at = text;; at++) {
		at += strspn(at, " ");
		size_t length = strcspn(at, " ,");
		size_t digits = strspn(at, "0123456789.");
		const char *next = at + length + strspn(at + length, " ");
		if (is_color(at, length) && paint->count < FX_MAX_COLORS) {
			shale_config_parse_color(at, paint->colors[paint->count++]);
		} else if (digits > 0 && length == digits + 3 &&
			   strncmp(at + digits, "deg", 3) == 0 && *next == '\0') {
			char *end;
			paint->degrees = strtof(at, &end);
			return end == at + digits && paint->degrees <= 360 && paint->count > 0;
		} else {
			return false;
		}
		at = next;
		if (*at != ',') {
			return *at == '\0';
		}
	}
}

static bool value_fits(enum config_type type, const char *value) {
	char *end;
	switch (type) {
	case CONFIG_STRING:
	case CONFIG_CHOICE: /* check_choice has its words */
		return true;
	case CONFIG_LIST: {
		char name[SHALE_MONITOR_IDENTITY_SIZE];
		for (const char *rest = value[0] != '\0' ? value : NULL;
		     shale_config_list_next(&rest, name, sizeof(name));) {
			if (name[0] == '\0') {
				return false;
			}
		}
		return true;
	}
	case CONFIG_INT: {
		if (value[0] == '\0') {
			return true;
		}
		errno = 0;
		long v = strtol(value, &end, 10);
		return *end == '\0' && errno == 0 && v >= INT_MIN && v <= INT_MAX;
	}
	case CONFIG_DOUBLE: {
		if (value[0] == '\0') {
			return true;
		}
		/* strtod alone also takes hex, inf and nan. */
		if (strspn(value, "0123456789+-.eE") != strlen(value)) {
			return false;
		}
		double v = strtod(value, &end);
		return end != value && *end == '\0' && isfinite(v);
	}
	case CONFIG_BOOL:
		return value[0] == '\0' || shale_config_parse_bool(value, &(bool){false});
	case CONFIG_COLOR:
		return is_color(value, strlen(value));
	case CONFIG_COLOR_OR_NONE:
		return value[0] == '\0' || value_fits(CONFIG_COLOR, value);
	case CONFIG_COLORS:
		return shale_config_parse_paint(value, &(struct fx_paint){0});
	case CONFIG_CURVE: {
		struct shale_curve curve;
		return value[0] == '\0' || shale_curve_parse(value, &curve);
	}
	case CONFIG_SIZE:
		return shale_size_parse(value, (struct shale_length[2]){0});
	case CONFIG_MAP_SIZE:
		return value[0] == '\0' || strcmp(value, "actual") == 0 ||
		       value_fits(CONFIG_SIZE, value);
	case CONFIG_POSITION:
		return shale_position_parse(value, (struct shale_length[2]){0});
	case CONFIG_WIDTHS:
		return shale_widths_parse(value, (double[SHALE_WIDTHS_MAX]){0}) > 0;
	case CONFIG_BOOL_AUTO:
		return strcmp(value, "auto") == 0 || value_fits(CONFIG_BOOL, value);
	case CONFIG_CURSOR_SIZE: {
		long v = strtol(value, &end, 10);
		return end != value && *end == '\0' && v >= 8 && v <= 256;
	}
	}
	return false;
}

/* Whether word is one of the words, which have a space between them. */
static bool has_word(const char *words, const char *word) {
	size_t len = strlen(word);
	for (; *words != '\0'; words += strspn(words, " ")) {
		size_t word_len = strcspn(words, " ");
		if (word_len == len && strncmp(words, word, len) == 0) {
			return true;
		}
		words += word_len;
	}
	return false;
}

static bool check_choice(struct shale_config_kv kv, char *err, size_t errlen) {
	const char *words = "";
	for (size_t i = 0; i < sizeof(choices) / sizeof(choices[0]); i++) {
		if (strcmp(choices[i].key, kv.key) == 0) {
			words = choices[i].words;
		}
	}
	const char *fallback = shale_config_default(kv.key);
	if (kv.value[0] == '\0' && fallback != NULL && fallback[0] == '\0') {
		return true; /* not set */
	}
	if (has_word(words, kv.value)) {
		return true;
	}
	snprintf(err, errlen, "invalid value '%s' for %s, not one of: %s%s", kv.value, kv.key,
		 words, ipc_renamed(kv.key, kv.value));
	return false;
}

static bool check_value(struct shale_config_kv kv, enum config_type type, char *err,
			size_t errlen) {
	if (type == CONFIG_CHOICE) {
		return check_choice(kv, err, errlen);
	}
	if (!value_fits(type, kv.value)) {
		const char *allowed = "";
		if (type == CONFIG_MAP_SIZE) {
			allowed = ": actual, or a size such as 800x600 or 50%x50%";
		} else if (type == CONFIG_POSITION) {
			allowed = ": a place such as 50%,50% or 20,-40";
		}
		snprintf(err, errlen, "invalid value '%s' for %s%s", kv.value, kv.key, allowed);
		return false;
	}
	const struct number_range *range = lookup_range(kv.key, type);
	if (range != NULL && kv.value[0] != '\0' &&
	    (atof(kv.value) < range->min || atof(kv.value) > range->max)) {
		snprintf(err, errlen, "%s for %s is not from %.10g to %.10g", kv.value, kv.key,
			 range->min, range->max);
		return false;
	}
	return true;
}

bool shale_rule_option_check(struct shale_config_kv kv, char *err, size_t errlen) {
	/* A rule stores its options as one string with spaces between them. */
	if (strpbrk(kv.value, " \t") != NULL) {
		snprintf(err, errlen, "option '%s' has a space in its value", kv.key);
		return false;
	}
	for (size_t i = 0; i < sizeof(rule_options) / sizeof(rule_options[0]); i++) {
		if (strcmp(rule_options[i].key, kv.key) == 0) {
			return check_value(kv, rule_options[i].type, err, errlen);
		}
	}
	snprintf(err, errlen, "no option '%s'%s", kv.key, ipc_renamed("rule", kv.key));
	return false;
}

const char *shale_rule_option_instead(const char *key) {
	static const struct {
		const char *key, *instead;
	} at_open[] = {
	    {"workspace", "node -w does that"},
	    {"monitor", "node -m does that"},
	    {"state", "node -t does that"},
	    {"level", "node -l does that"},
	    {"go_to_window", "node -f does that"},
	    {"x11_popup_focus", "rule -a does that"},
	    {"sticky", "node -g does that"},
	    {"protected", "node -g does that"},
	    {"marked", "node -g does that"},
	    {"urgent", "node -g does that"},
	    {"minimized", "node -g does that"},
	    {"size", "node --place does that"},
	    {"position", "node --place does that"},
	    {"blur_strength", "only a layer surface has it"},
	};
	for (size_t i = 0; i < sizeof(at_open) / sizeof(at_open[0]); i++) {
		if (strcmp(at_open[i].key, key) == 0) {
			return at_open[i].instead;
		}
	}
	return NULL;
}

const char *const shale_keymap_keys[SHALE_KEYMAP_KEYS] = {
    "keyboard.rules", "keyboard.model", "keyboard.layout", "keyboard.variant", "keyboard.options"};

bool shale_config_is_keymap_key(const char *key) {
	for (size_t i = 0; i < SHALE_KEYMAP_KEYS; i++) {
		if (strcmp(shale_keymap_keys[i], key) == 0) {
			return true;
		}
	}
	return false;
}

/* The key inside a device key, or NULL with the reason in err. A name can hold ':'. */
static const char *device_base(const char *key, char *err, size_t errlen) {
	const char *base = strrchr(key, ':') + 1;
	if ((strncmp(base, "input.", 6) != 0 && !shale_config_is_keymap_key(base)) ||
	    strcmp(base, "input.tablet_monitor") == 0) {
		snprintf(err, errlen, "'%s' is not a setting of one device", base);
		return NULL;
	}
	const char *type = key + strlen(SHALE_DEVICE_SCOPE "type:");
	/* A device can have the name "type". */
	if (strncmp(key, SHALE_DEVICE_SCOPE "type:", strlen(SHALE_DEVICE_SCOPE "type:")) == 0 &&
	    base > type) {
		char word[32];
		snprintf(word, sizeof(word), "%.*s", (int)(base - 1 - type), type);
		if (!check_choice((struct shale_config_kv){"type", word}, err, errlen)) {
			return NULL;
		}
	}
	return base;
}

/* Whether a workspace, or else a monitor, can have the key for itself. */
static bool check_scope(const char *key, bool workspace, char *err, size_t errlen) {
	if (has_word(workspace_keys, key)) {
		return true;
	}
	bool monitor = has_word(monitor_keys, key);
	if (monitor && !workspace) {
		return true;
	}
	snprintf(err, errlen, "%s is %s", key,
		 monitor ? "for a monitor and not for a workspace" : "only for all of shale");
	return false;
}

bool shale_config_check(struct shale_config_kv kv, char *err, size_t errlen) {
	const char *key = kv.key;
	const char *value = kv.value;
	/* Checked here so Lua and IPC writes both fail instead of storing a truncated entry. */
	struct shale_config_entry *entry = NULL;
	if (strlen(key) >= sizeof(entry->key) || strlen(value) >= sizeof(entry->value)) {
		snprintf(err, errlen, "config key longer than %zu or value longer than %zu bytes",
			 sizeof(entry->key) - 1, sizeof(entry->value) - 1);
		return false;
	}
	/* A scoped key is "workspace:<workspace>:key" or "monitor:<id>:key". The key
	 * itself may hold ':' (mirror.MAKE:MODEL:SERIAL), so strip only these prefixes. */
	static const char *const scopes[] = {"workspace:", "monitor:"};
	const char *base = key, *scope = NULL;
	for (size_t i = 0; i < sizeof(scopes) / sizeof(scopes[0]); i++) {
		size_t len = strlen(scopes[i]);
		const char *rest =
		    strncmp(key, scopes[i], len) == 0 ? strchr(key + len, ':') : NULL;
		if (rest != NULL) {
			base = rest + 1;
			scope = scopes[i];
			break;
		}
	}
	if (strncmp(key, SHALE_DEVICE_SCOPE, strlen(SHALE_DEVICE_SCOPE)) == 0) {
		base = device_base(key, err, errlen);
		if (base == NULL) {
			return false;
		}
	}
	enum config_type type;
	if (!lookup_type(base, &type)) {
		snprintf(err, errlen, "unknown config key '%s'%s", base,
			 ipc_renamed("setting", base));
		return false;
	}
	if (scope != NULL && !check_scope(base, scope == scopes[0], err, errlen)) {
		return false;
	}
	return check_value((struct shale_config_kv){base, value}, type, err, errlen);
}

void shale_config_set_defaults(struct shale_server *server) {
	for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++) {
		shale_config_set(server, defaults[i].key, defaults[i].value);
	}
}
