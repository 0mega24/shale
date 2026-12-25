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

static void parse_color_value(const char *value, float out[4]) {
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
			parse_color_value(at, paint->colors[paint->count++]);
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

static bool check_choice(struct shale_config_kv kv, char *err, size_t errlen) {
	const char *words = "";
	for (size_t i = 0; i < sizeof(choices) / sizeof(choices[0]); i++) {
		if (strcmp(choices[i].key, kv.key) == 0) {
			words = choices[i].words;
		}
	}
	size_t len = strlen(kv.value);
	const char *fallback = shale_config_default(kv.key);
	if (len == 0 && fallback != NULL && fallback[0] == '\0') {
		return true; /* not set */
	}
	for (const char *word = words; *word != '\0'; word += strspn(word, " ")) {
		size_t word_len = strcspn(word, " ");
		if (word_len == len && strncmp(word, kv.value, len) == 0) {
			return true;
		}
		word += word_len;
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
		snprintf(err, errlen, "invalid value '%s' for %s", kv.value, kv.key);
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

/* The start of a key that is for one input device: "device:<name>:input.KEY", or
 * "device:type:<type>:input.KEY". */
#define DEVICE_SCOPE "device:"

/* The key inside a device key, or NULL with the reason in err. A name can hold ':'. */
static const char *device_base(const char *key, char *err, size_t errlen) {
	const char *base = strrchr(key, ':') + 1;
	if (strncmp(base, "input.", 6) != 0 || strcmp(base, "input.tablet_monitor") == 0) {
		snprintf(err, errlen, "'%s' is not a setting of one device", base);
		return NULL;
	}
	const char *type = key + strlen(DEVICE_SCOPE "type:");
	/* A device can have the name "type". */
	if (strncmp(key, DEVICE_SCOPE "type:", strlen(DEVICE_SCOPE "type:")) == 0 && base > type) {
		char word[32];
		snprintf(word, sizeof(word), "%.*s", (int)(base - 1 - type), type);
		if (!check_choice((struct shale_config_kv){"type", word}, err, errlen)) {
			return NULL;
		}
	}
	return base;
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
	const char *base = key;
	for (size_t i = 0; i < sizeof(scopes) / sizeof(scopes[0]); i++) {
		size_t len = strlen(scopes[i]);
		const char *rest =
		    strncmp(key, scopes[i], len) == 0 ? strchr(key + len, ':') : NULL;
		if (rest != NULL) {
			base = rest + 1;
			break;
		}
	}
	if (strncmp(key, DEVICE_SCOPE, strlen(DEVICE_SCOPE)) == 0) {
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
	return check_value((struct shale_config_kv){base, value}, type, err, errlen);
}

static uint32_t key_hash(const char *key) {
	uint32_t h = 2166136261u; /* FNV-1a */
	for (const unsigned char *p = (const unsigned char *)key; *p; p++) {
		h ^= *p;
		h *= 16777619u;
	}
	return h;
}

static unsigned *scope_counter(struct shale_config *config, const char *key) {
	if (strncmp(key, "workspace:", 10) == 0) {
		return &config->scoped_subspace;
	}
	if (strncmp(key, "monitor:", 8) == 0) {
		return &config->scoped_monitor;
	}
	return NULL;
}

static struct shale_config_entry *find_entry(const struct shale_server *server, const char *key) {
	uint32_t h = key_hash(key);
	for (struct shale_config_entry *e = server->config.buckets[h % SHALE_CONFIG_BUCKETS];
	     e != NULL; e = e->hash_next) {
		if (e->hash == h && strcmp(e->key, key) == 0) {
			return e;
		}
	}
	return NULL;
}

static struct shale_config_entry *entry_create(struct shale_server *server, const char *key) {
	struct shale_config_entry *e = shale_xcalloc(1, sizeof(*e));
	snprintf(e->key, sizeof(e->key), "%s", key);
	e->hash = key_hash(e->key);
	struct shale_config_entry **bucket =
	    &server->config.buckets[e->hash % SHALE_CONFIG_BUCKETS];
	e->hash_next = *bucket;
	*bucket = e;
	unsigned *count = scope_counter(&server->config, e->key);
	if (count != NULL) {
		(*count)++;
	}
	wl_list_insert(&server->config.entries, &e->link);
	return e;
}

static void entry_destroy(struct shale_server *server, struct shale_config_entry *e) {
	struct shale_config_entry **p = &server->config.buckets[e->hash % SHALE_CONFIG_BUCKETS];
	while (*p != NULL && *p != e) {
		p = &(*p)->hash_next;
	}
	if (*p == e) {
		*p = e->hash_next;
	}
	unsigned *count = scope_counter(&server->config, e->key);
	if (count != NULL && *count > 0) {
		(*count)--;
	}
	wl_list_remove(&e->link);
	free(e);
}

static void scoped_key(char *out, size_t out_len, const char *scope, uint32_t id, const char *key) {
	snprintf(out, out_len, "%s:%u:%s", scope, id, key);
}

static void scoped_key_name(char *out, size_t out_len, const char *scope, const char *name,
			    const char *key) {
	snprintf(out, out_len, "%s:%s:%s", scope, name, key);
}

void shale_config_init(struct shale_server *server) {
	memset(&server->config, 0, sizeof(server->config));
	wl_list_init(&server->config.entries);
	server->config.defer_input = true; /* the devices read them all */
	for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++) {
		shale_config_set(server, defaults[i].key, defaults[i].value);
	}
	server->config.defer_input = false;
	shale_input_apply_keyboard(server);
}

void shale_config_finish(struct shale_server *server) {
	struct shale_config_entry *e, *tmp;
	wl_list_for_each_safe(e, tmp, &server->config.entries, link) {
		entry_destroy(server, e);
	}
}

/* The result borrows config storage; copy it before changes. */
const char *shale_config_get(const struct shale_server *server, const char *key) {
	struct shale_config_entry *e = find_entry(server, key);
	if (e == NULL) {
		return NULL;
	}
	return e->value;
}

static bool config_set(struct shale_server *server, const char *key, bool from_lua,
		       const char *value) {
	char err[128];
	if (!shale_config_check((struct shale_config_kv){key, value}, err, sizeof(err))) {
		return false;
	}
	struct shale_config_entry *e = find_entry(server, key);
	if (e == NULL) {
		e = entry_create(server, key);
	}
	char previous[sizeof(e->value)];
	snprintf(previous, sizeof(previous), "%s", e->value);
	bool previous_lua = e->from_lua;
	snprintf(e->value, sizeof(e->value), "%s", value);
	e->from_lua = from_lua;
	bool device_key =
	    strncmp(key, "input.", 6) == 0 || strncmp(key, DEVICE_SCOPE, strlen(DEVICE_SCOPE)) == 0;
	if (device_key && !server->config.defer_input) {
		shale_input_configure_devices(server);
	}
	if (strncmp(key, "keyboard.", 9) == 0 && !server->config.defer_input &&
	    !shale_input_apply_keyboard(server)) {
		snprintf(e->value, sizeof(e->value), "%s", previous);
		e->from_lua = previous_lua;
		return false;
	}
	if (strcmp(key, "monitor.primary") == 0) {
		shale_events_changed(server, SHALE_EVENTS_MONITORS);
	}
	if (strncmp(key, "mirror.", 7) == 0) {
		shale_mirror_update_all(server);
	}
	return true;
}

bool shale_config_set(struct shale_server *server, const char *key, const char *value) {
	return config_set(server, key, false, value);
}

bool shale_config_set_lua(struct shale_server *server, const char *key, const char *value) {
	return config_set(server, key, true, value);
}

void shale_config_applied(struct shale_server *server, const char *key) {
	/* A set key reconciles by itself; only a reload can drop one. */
	if (key == NULL) {
		shale_mirror_update_all(server);
	}
	if (key == NULL || strncmp(key, "blur.", 5) == 0) {
		shale_fx_blur_configure(server);
	}
	if (key == NULL || strncmp(key, "cursor.", 7) == 0) {
		shale_seat_cursor_configure(server);
	}
	if (key == NULL || strncmp(key, "underscan.", 10) == 0) {
		shale_layer_configure_all(server);
	}
	if (key == NULL || strcmp(key, "tilt") == 0) {
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			shale_tilt_configure(output);
		}
	}
	if (key == NULL || strcmp(key, "hdr") == 0 || strcmp(key, "sdr_brightness") == 0) {
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			shale_hdr_configure(output);
		}
	}
	if (key != NULL && strcmp(key, "monitor.primary") == 0) {
		shale_placement_update(server);	 /* a reload does it itself */
		shale_mirror_update_all(server); /* one can show the primary monitor */
	}
	if (key == NULL || strncmp(key, "zoom.", 5) == 0) {
		shale_zoom_configure(server);
	}
	shale_placement_relayout(server);
	shale_effects_apply_all(server);
}

bool shale_config_clear_lua_owned(struct shale_server *server, char (*keep)[SHALE_SCOPED_KEY_SIZE],
				  size_t count) {
	bool cleared = false;
	struct shale_config_entry *e, *tmp;
	wl_list_for_each_safe(e, tmp, &server->config.entries, link) {
		size_t i = 0;
		while (i < count && strcmp(keep[i], e->key) != 0) {
			i++;
		}
		if (!e->from_lua || i < count) {
			continue;
		}
		cleared = true;
		/* A key init.lua no longer sets returns to its built-in default. */
		const char *value = shale_config_default(e->key);
		if (value != NULL) {
			snprintf(e->value, sizeof(e->value), "%s", value);
			e->from_lua = false;
		} else {
			entry_destroy(server, e);
		}
	}
	return cleared;
}

void shale_config_device_key(char out[SHALE_SCOPED_KEY_SIZE], const char *match, const char *key) {
	snprintf(out, SHALE_SCOPED_KEY_SIZE, DEVICE_SCOPE "%s:%s", match, key);
}

const char *shale_config_get_for_device(struct shale_server *server,
					struct shale_config_device device, const char *key) {
	char scoped[SHALE_SCOPED_KEY_SIZE];
	shale_config_device_key(scoped, device.name, key);
	const char *value = shale_config_get(server, scoped);
	if (value == NULL && device.type != NULL) {
		snprintf(scoped, sizeof(scoped), DEVICE_SCOPE "type:%s:%s", device.type, key);
		value = shale_config_get(server, scoped);
	}
	if (value == NULL) {
		value = shale_config_get(server, key);
	}
	return value;
}

const char *shale_config_get_for_monitor(const struct shale_server *server, shale_id m,
					 const char *key) {
	if (m != 0) {
		char scoped[256];
		const char *v = NULL;
		if (server->config.scoped_monitor > 0) {
			scoped_key(scoped, sizeof(scoped), "monitor", m, key);
			v = shale_config_get(server, scoped);
		}
		if (v != NULL) {
			return v;
		}
	}
	return shale_config_get(server, key);
}

const char *shale_config_get_for_subspace(struct shale_server *server, shale_id d,
					  const char *key) {
	if (d != 0) {
		char scoped[256];
		const char *v = NULL;
		if (server->config.scoped_subspace > 0) {
			scoped_key_name(scoped, sizeof(scoped), "workspace",
					shale_subspace_name(server, d), key);
			v = shale_config_get(server, scoped);
		}
		if (v != NULL) {
			return v;
		}
		return shale_config_get_for_monitor(server, shale_subspace_monitor(server, d), key);
	}
	return shale_config_get(server, key);
}

bool shale_config_set_for_monitor(struct shale_server *server, shale_id m,
				  struct shale_config_kv kv, bool from_lua) {
	if (m == 0) {
		return false;
	}
	char scoped[256];
	scoped_key(scoped, sizeof(scoped), "monitor", m, kv.key);
	return config_set(server, scoped, from_lua, kv.value);
}

bool shale_config_set_for_subspace(struct shale_server *server, shale_id d,
				   struct shale_config_kv kv, bool from_lua) {
	if (d == 0) {
		return false;
	}
	char scoped[256];
	scoped_key_name(scoped, sizeof(scoped), "workspace", shale_subspace_name(server, d),
			kv.key);
	return config_set(server, scoped, from_lua, kv.value);
}

bool shale_config_parse_bool(const char *text, bool *value) {
	static const struct {
		const char *word;
		bool value;
	} words[] = {{"true", true},   {"on", true},   {"1", true},
		     {"false", false}, {"off", false}, {"0", false}};
	for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
		if (strcmp(text, words[i].word) == 0) {
			*value = words[i].value;
			return true;
		}
	}
	return false;
}

double shale_config_get_double(struct shale_server *server, const char *key, double fallback) {
	return shale_config_get_double_for_subspace(server, 0, key, fallback);
}

int shale_config_get_int(struct shale_server *server, const char *key, int fallback) {
	return shale_config_get_int_for_subspace(server, 0, key, fallback);
}

bool shale_config_get_bool(struct shale_server *server, const char *key, bool fallback) {
	return shale_config_get_bool_for_subspace(server, 0, key, fallback);
}

void shale_config_get_color(struct shale_server *server, const char *key, float out[4]) {
	parse_color_value(shale_config_get(server, key), out);
}

double shale_config_get_double_for_subspace(struct shale_server *server, shale_id d,
					    const char *key, double fallback) {
	const char *v = shale_config_get_for_subspace(server, d, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return atof(v);
}

int shale_config_get_int_for_subspace(struct shale_server *server, shale_id d, const char *key,
				      int fallback) {
	const char *v = shale_config_get_for_subspace(server, d, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return atoi(v);
}

bool shale_config_get_bool_for_subspace(struct shale_server *server, shale_id d, const char *key,
					bool fallback) {
	const char *v = shale_config_get_for_subspace(server, d, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	bool value = false;
	shale_config_parse_bool(v, &value);
	return value;
}

int shale_subspace_border_width(struct shale_server *server, shale_id d) {
	int width = shale_config_get_int_for_subspace(server, d, "border_width", BORDER_WIDTH);
	return width > 0 ? width : 0;
}

void shale_config_get_color_for_subspace(struct shale_server *server, shale_id d, const char *key,
					 float out[4]) {
	parse_color_value(shale_config_get_for_subspace(server, d, key), out);
}
