// SPDX-License-Identifier: BSD-2-Clause
/* The colors of a window border: what the settings and the rules say, the fade from one paint to
 * the next, also of the dimming, and the gradient of the focused window that turns. */
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/backend/session.h>

#include "shale.h"

#define TURN_STEP_MS 34 /* less than 30 steps in a second */
#define BATTERY_CHECK_MS 10000

static const char *const color_keys[SHALE_BORDER_COLORS] = {
    [SHALE_BORDER_FOCUSED] = "focused_border_color",
    [SHALE_BORDER_NORMAL] = "unfocused_border_color",
    [SHALE_BORDER_URGENT] = "urgent_border_color",
    [SHALE_BORDER_MARKED] = "marked_border_color",
    [SHALE_BORDER_PROTECTED] = "protected_border_color",
    [SHALE_BORDER_STICKY] = "sticky_border_color",
    [SHALE_BORDER_FLOATING] = "floating_border_color",
    [SHALE_BORDER_RECORDING] = "recording_border_color",
    [SHALE_BORDER_PRIVATE] = "private_border_color",
    [SHALE_BORDER_KEYBOARD_GRABBED] = "keyboard_grabbed_border_color",
    [SHALE_BORDER_MAXIMIZED] = "maximized_border_color",
    [SHALE_BORDER_KEEPS_AWAKE] = "keeps_awake_border_color",
    [SHALE_BORDER_MONITOR_FOCUSED] = "monitor_focused_border_color",
    [SHALE_BORDER_UNRESPONSIVE] = "unresponsive_border_color",
};

void shale_border_read_rules(struct shale_toplevel *toplevel) {
	struct shale_rule_effects *effects = &toplevel->rule_effects;
	for (int i = 0; i < SHALE_BORDER_COLORS; i++) {
		char value[256];
		struct fx_paint *paint = &effects->border_color[i];
		/* Only a state can have no color. */
		effects->border_color_set[i] =
		    shale_rule_match_option(toplevel->server, toplevel, color_keys[i], value,
					    sizeof(value)) &&
		    (shale_config_parse_paint(value, paint) ||
		     (value[0] == '\0' && i >= SHALE_BORDER_MARKED));
	}
}

/* No color: this state is not shown. */
static struct fx_paint color_of(struct shale_toplevel *toplevel, enum shale_border_color which) {
	if (toplevel->rule_effects.border_color_set[which]) {
		return toplevel->rule_effects.border_color[which];
	}
	shale_id d = shale_toplevel_config_subspace(toplevel);
	const char *text = shale_config_get_for_subspace(toplevel->server, d, color_keys[which]);
	struct fx_paint paint;
	shale_config_parse_paint(text, &paint);
	return paint;
}

/* The first color of the focus stays, and the others give up their places for the states. The first
 * state is at the end of the border, and the last ones are left out when there are too many. */
static void add_states(struct shale_toplevel *toplevel, struct fx_paint *paint) {
	unsigned int flags = shale_toplevel_flags(toplevel), shown = toplevel->shown_states;
	const struct {
		enum shale_border_color color;
		bool on;
	} states[] = {
	    {SHALE_BORDER_RECORDING, (shown & SHALE_SHOWN_RECORDING) != 0},
	    {SHALE_BORDER_PRIVATE, (shown & SHALE_SHOWN_PRIVATE) != 0},
	    {SHALE_BORDER_KEYBOARD_GRABBED, (shown & SHALE_SHOWN_KEYBOARD_GRABBED) != 0},
	    {SHALE_BORDER_PROTECTED, (flags & SHALE_WINDOW_FLAG_PROTECTED) != 0},
	    {SHALE_BORDER_STICKY, (flags & SHALE_WINDOW_FLAG_STICKY) != 0},
	    {SHALE_BORDER_MARKED, (flags & SHALE_WINDOW_FLAG_MARKED) != 0},
	    {SHALE_BORDER_FLOATING, shale_toplevel_is_floating(toplevel)},
	    {SHALE_BORDER_MAXIMIZED, (shown & SHALE_SHOWN_MAXIMIZED) != 0},
	    {SHALE_BORDER_KEEPS_AWAKE, (shown & SHALE_SHOWN_KEEPS_AWAKE) != 0},
	};
	struct fx_paint colors[FX_MAX_COLORS - 1];
	int count = 0;
	for (size_t i = 0; i < sizeof(states) / sizeof(states[0]) && count < FX_MAX_COLORS - 1;
	     i++) {
		if (states[i].on) {
			colors[count] = color_of(toplevel, states[i].color);
			count += colors[count].count > 0;
		}
	}
	paint->count = min_int(paint->count, FX_MAX_COLORS - count);
	while (count > 0) {
		memcpy(paint->colors[paint->count++], colors[--count].colors[0],
		       sizeof(paint->colors[0]));
	}
}

struct fx_paint shale_toplevel_focus_paint(struct shale_toplevel *toplevel, bool focused,
					   bool urgent) {
	return color_of(toplevel, urgent    ? SHALE_BORDER_URGENT
				  : focused ? SHALE_BORDER_FOCUSED
					    : SHALE_BORDER_NORMAL);
}

struct fx_paint shale_toplevel_border_paint(struct shale_toplevel *toplevel, bool focused,
					    bool urgent) {
	struct fx_paint paint = {0};
	if (!urgent && (toplevel->shown_states & SHALE_SHOWN_UNRESPONSIVE)) {
		paint = color_of(toplevel, SHALE_BORDER_UNRESPONSIVE);
	} else if (!urgent && !focused && (toplevel->shown_states & SHALE_SHOWN_MONITOR_FOCUSED)) {
		paint = color_of(toplevel, SHALE_BORDER_MONITOR_FOCUSED);
	}
	if (paint.count == 0) {
		paint = shale_toplevel_focus_paint(toplevel, focused, urgent);
	}
	add_states(toplevel, &paint);
	for (int i = 0; i < paint.count; i++) {
		scene_rect_color_apply_opacity(paint.colors[i], 1);
	}
	if (focused) {
		paint.degrees = fmodf(paint.degrees + toplevel->border_paint.turned, 360);
	}
	return paint;
}

/* --- the fade */
static void color_at(const struct fx_paint *paint, float place, float out[4]) {
	float at = place * (float)(paint->count - 1);
	int last = clamp_int(paint->count - 1, 0, FX_MAX_COLORS - 1);
	int first = clamp_int((int)at, 0, last), second = min_int(first + 1, last);
	for (int i = 0; i < 4; i++) {
		float from = paint->colors[first][i], to = paint->colors[second][i];
		out[i] = from + (to - from) * (at - (float)first);
	}
}

static struct fx_paint mix_paints(const struct fx_paint *from, const struct fx_paint *to,
				  float part) {
	struct fx_paint mixed = {.count = max_int(from->count, to->count), .degrees = to->degrees};
	for (int i = 0; i < mixed.count; i++) {
		float place = mixed.count > 1 ? (float)i / (float)(mixed.count - 1) : 0;
		float a[4], b[4];
		color_at(from, place, a);
		color_at(to, place, b);
		for (int k = 0; k < 4; k++) {
			mixed.colors[i][k] = a[k] + (b[k] - a[k]) * part;
		}
	}
	if (to->count < 2) { /* one color has no direction */
		mixed.degrees = from->degrees;
	} else if (from->count > 1) {
		mixed.degrees -= remainderf(to->degrees - from->degrees, 360) * (1 - part);
	}
	return mixed;
}

static struct fx_paint paint_at(struct shale_border_paint *state, uint32_t now) {
	uint32_t elapsed = shale_ms_since(state->start_ms, now);
	if (state->fades && elapsed >= state->duration_ms) {
		state->fades = false;
	}
	return state->fades ? mix_paints(&state->from, &state->to,
					 (float)elapsed / (float)state->duration_ms)
			    : state->to;
}

/* How long a fade takes that starts now. 0: at once, as is the first paint. */
static int fade_ms(struct shale_toplevel *toplevel, const struct shale_border_paint *state,
		   const char *key) {
	shale_id d = shale_toplevel_config_subspace(toplevel);
	return state->to.count == 0
		   ? 0
		   : shale_config_get_int_for_subspace(toplevel->server, d, key, 0);
}

static struct fx_paint fade_to(struct shale_server *server, struct shale_border_paint *state,
			       const struct fx_paint *paint, int duration) {
	uint32_t now = shale_now_msec();
	struct fx_paint shown = paint_at(state, now);
	struct fx_paint before = state->to;
	before.degrees = paint->degrees; /* only colors fade */
	bool other = !fx_paint_same(&before, paint);
	state->to = *paint;
	if (duration <= 0) {
		state->fades = false;
	} else if (other) {
		state->fades = !fx_paint_same(&shown, paint);
		state->from = shown;
		state->start_ms = now;
		state->duration_ms = (uint32_t)duration;
		if (state->fades) {
			shale_animation_schedule(server);
		}
	}
	return paint_at(state, now);
}

struct fx_paint shale_border_fade_to(struct shale_toplevel *toplevel, const struct fx_paint *paint,
				     bool at_once) {
	struct shale_border_paint *state = &toplevel->border_paint;
	int duration = at_once ? 0 : fade_ms(toplevel, state, "border.fade_ms");
	if (duration > 0 && !fx_rect_is_seen(toplevel->border[0])) {
		duration = 0;
	}
	return fade_to(toplevel->server, state, paint, duration);
}

void shale_dim_fade_to(struct shale_toplevel *toplevel, float color[static 4]) {
	struct shale_border_paint *state = &toplevel->dim_paint;
	int x, y;
	bool is_shown = wlr_scene_node_coords(&toplevel->scene_tree->node, &x, &y);
	int duration = is_shown ? fade_ms(toplevel, state, "dim_unfocused.fade_ms") : 0;
	struct fx_paint paint = {.count = 1};
	memcpy(paint.colors[0], color, sizeof(paint.colors[0]));
	paint = fade_to(toplevel->server, state, &paint, duration);
	memcpy(color, paint.colors[0], sizeof(paint.colors[0]));
}

static void show_paint(struct shale_toplevel *toplevel, struct fx_paint paint) {
	shale_paint_apply_opacity(&paint, shale_toplevel_render_opacity(toplevel));
	fx_rect_set_paint(toplevel->border[0], &paint);
}

bool shale_toplevel_fade_tick(struct shale_toplevel *toplevel) {
	/* Not the time of the animation step: the step itself can start a fade, after that time. */
	uint32_t now = shale_now_msec();
	if (toplevel->border_paint.fades && toplevel->border[0] != NULL) {
		show_paint(toplevel, paint_at(&toplevel->border_paint, now));
	}
	if (toplevel->dim_paint.fades && toplevel->dim_overlay != NULL) {
		struct fx_paint dim = paint_at(&toplevel->dim_paint, now);
		wlr_scene_rect_set_color(toplevel->dim_overlay, dim.colors[0]);
	}
	return toplevel->border_paint.fades || toplevel->dim_paint.fades;
}

void shale_paint_apply_opacity(struct fx_paint *paint, double opacity) {
	for (int i = 0; i < paint->count; i++) {
		for (int k = 0; k < 4; k++) {
			paint->colors[i][k] *= (float)opacity;
		}
	}
}

/* --- the gradient that turns */
static void read_word(const char *folder, const char *supply, const char *file, char word[32]) {
	char path[512];
	snprintf(path, sizeof(path), "%s/%s/%s", folder, supply, file);
	word[0] = '\0';
	FILE *stream = fopen(path, "re");
	if (stream != NULL) {
		if (fscanf(stream, "%31s", word) != 1) {
			word[0] = '\0';
		}
		fclose(stream);
	}
}

/* The battery of a mouse has the scope Device. */
static bool battery_drains(void) {
	const char *folder = getenv("SHALE_POWER_SUPPLY_DIR");
	folder = folder != NULL ? folder : "/sys/class/power_supply";
	DIR *supplies = opendir(folder);
	bool drains = false;
	for (struct dirent *entry; supplies != NULL && !drains && (entry = readdir(supplies));) {
		char type[32], scope[32], status[32];
		read_word(folder, entry->d_name, "type", type);
		if (strcmp(type, "Battery") == 0) {
			read_word(folder, entry->d_name, "scope", scope);
			read_word(folder, entry->d_name, "status", status);
			drains = strcmp(scope, "Device") != 0 && strcmp(status, "Discharging") == 0;
		}
	}
	if (supplies != NULL) {
		closedir(supplies);
	}
	return drains;
}

/* shortcut: a look at the files every 10 s, only while a border could turn. The events of udev tell
 * it at once, when something else needs them too. */
static bool on_battery(struct shale_border_turn *turn, uint32_t now) {
	if (!turn->battery_known || now - turn->battery_ms >= BATTERY_CHECK_MS) {
		turn->battery = battery_drains();
		turn->battery_known = true;
		turn->battery_ms = now;
	}
	return turn->battery;
}

/* The window whose border turns now, but for the battery, or NULL. duration: of one turn. */
static struct shale_toplevel *find_turning(struct shale_server *server, int *duration) {
	struct shale_toplevel *toplevel = server->focused_toplevel;
	if (toplevel == NULL || toplevel->border_paint.to.count < 2 ||
	    toplevel->border[0] == NULL) {
		return NULL;
	}
	*duration = shale_config_get_int_for_subspace(
	    server, shale_toplevel_config_subspace(toplevel), "border.turn_ms", 0);
	bool rests = *duration <= 0 || server->session_locked || server->idle.current_stage >= 0 ||
		     server->overview.active ||
		     (server->session != NULL && !server->session->active);
	return rests || !fx_rect_is_seen(toplevel->border[0]) ? NULL : toplevel;
}

static int turn_step(void *data) {
	struct shale_server *server = data;
	struct shale_border_turn *turn = &server->border_turn;
	int duration;
	struct shale_toplevel *toplevel = find_turning(server, &duration);
	turn->runs = toplevel != NULL;
	if (toplevel == NULL) {
		return 0;
	}
	uint32_t now = shale_now_msec();
	if (on_battery(turn, now)) {
		wl_event_source_timer_update(turn->timer, BATTERY_CHECK_MS);
		return 0;
	}
	struct shale_border_paint *state = &toplevel->border_paint;
	/* It goes on where it stopped. */
	int elapsed = clamp_int((int)(now - turn->last_ms), 0, 3 * TURN_STEP_MS);
	float step = 360.0f * (float)elapsed / (float)duration;
	turn->last_ms = now;
	state->turned = fmodf(state->turned + step, 360);
	state->to.degrees = fmodf(state->to.degrees + step, 360);
	show_paint(toplevel, paint_at(state, now));
	wl_event_source_timer_update(turn->timer, TURN_STEP_MS);
	return 0;
}

void shale_border_turn_start(struct shale_server *server) {
	struct shale_border_turn *turn = &server->border_turn;
	int duration;
	if (turn->runs || find_turning(server, &duration) == NULL) {
		return;
	}
	if (turn->timer == NULL) {
		struct wl_event_loop *loop = wl_display_get_event_loop(server->wl_display);
		turn->timer = wl_event_loop_add_timer(loop, turn_step, server);
	}
	if (turn->timer != NULL) {
		turn->runs = true;
		turn->last_ms = shale_now_msec();
		wl_event_source_timer_update(turn->timer, TURN_STEP_MS);
	}
}
