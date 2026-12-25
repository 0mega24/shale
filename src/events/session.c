// SPDX-License-Identifier: BSD-2-Clause
#include <xkbcommon/xkbcommon.h>
#include <yyjson.h>

#include "events.h"

/* The parts of the session object that are more than a number. */

yyjson_mut_val *shale_idle_value(yyjson_mut_doc *doc, struct shale_server *server) {
	const struct shale_idle_state *idle = &server->idle;
	if (idle->current_stage < 0) {
		return yyjson_mut_null(doc);
	}
	return shale_text_value(doc, idle->entries[idle->current_stage].action);
}

static yyjson_mut_val *chord_text(yyjson_mut_doc *doc, const struct shale_binding *b, int index) {
	char text[sizeof(b->combo)];
	shale_binding_chord_text(b, index, text);
	return shale_text_value(doc, text);
}

/* True when an earlier binding goes on with the same key: one entry stands for all of them. */
static bool is_listed(struct shale_binding *const *candidates, int i, int depth) {
	const struct shale_chord *chord = &candidates[i]->chords[depth];
	for (int k = 0; k < i; k++) {
		const struct shale_chord *other = &candidates[k]->chords[depth];
		if (candidates[k]->chord_count > depth + 1 && other->keysym == chord->keysym &&
		    other->modifiers == chord->modifiers && other->flags == chord->flags) {
			return true;
		}
	}
	return false;
}

yyjson_mut_val *shale_chain_value(yyjson_mut_doc *doc, struct shale_server *server) {
	const struct shale_binds *binds = &server->binds;
	struct shale_binding *const *candidates = binds->candidates;
	int count = binds->candidate_count, depth = binds->depth;
	if (binds->table_depth >= 0) {
		candidates = binds->table_candidates;
		count = binds->table_candidate_count;
		depth = binds->table_depth;
	}
	if (count == 0) {
		return yyjson_mut_null(doc);
	}
	yyjson_mut_val *chord = yyjson_mut_obj(doc);
	yyjson_mut_val *keys = yyjson_mut_obj_add_arr(doc, chord, "keys");
	for (int i = 0; i < depth; i++) {
		yyjson_mut_arr_append(keys, chord_text(doc, candidates[0], i));
	}
	yyjson_mut_val *next = yyjson_mut_obj_add_arr(doc, chord, "next");
	for (int i = 0; i < count; i++) {
		const struct shale_binding *b = candidates[i];
		bool last = b->chord_count == depth + 1;
		if (!last && is_listed(candidates, i, depth)) {
			continue;
		}
		yyjson_mut_val *entry = yyjson_mut_arr_add_obj(doc, next);
		yyjson_mut_obj_add_val(doc, entry, "key", chord_text(doc, b, depth));
		if (!last) {
			yyjson_mut_obj_add_null(doc, entry, "command");
			yyjson_mut_obj_add_null(doc, entry, "label");
			continue;
		}
		char command[SHALE_BINDING_COMMAND_SIZE];
		shale_binding_command_text(b, command);
		yyjson_mut_obj_add_val(doc, entry, "command", shale_text_value(doc, command));
		yyjson_mut_obj_add_val(doc, entry, "label",
				       b->options.label[0] != '\0'
					   ? shale_text_value(doc, b->options.label)
					   : yyjson_mut_null(doc));
	}
	return chord;
}

yyjson_mut_val *shale_keyboard_value(yyjson_mut_doc *doc, struct shale_server *server,
				     const struct shale_keyboard_shown *shown) {
	struct xkb_keymap *keymap = shale_keyboard_shown_keymap(server);
	if (shown->keymap == 0 || keymap == NULL) {
		return yyjson_mut_null(doc);
	}
	yyjson_mut_val *keyboard = yyjson_mut_obj(doc);
	const char *name = xkb_keymap_layout_get_name(keymap, shown->layout);
	yyjson_mut_obj_add_val(doc, keyboard, "layout", shale_text_value(doc, name ? name : ""));
	yyjson_mut_val *layouts = yyjson_mut_obj_add_arr(doc, keyboard, "layouts");
	for (xkb_layout_index_t i = 0; i < xkb_keymap_num_layouts(keymap); i++) {
		name = xkb_keymap_layout_get_name(keymap, i);
		yyjson_mut_arr_append(layouts, shale_text_value(doc, name ? name : ""));
	}
	yyjson_mut_obj_add_bool(doc, keyboard, "capslock", shown->capslock != 0);
	yyjson_mut_obj_add_bool(doc, keyboard, "numlock", shown->numlock != 0);
	return keyboard;
}

yyjson_mut_val *shale_config_value(yyjson_mut_doc *doc, struct shale_server *server) {
	const struct shale_config_errors *errors = &server->config_errors;
	yyjson_mut_val *config = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_uint(doc, config, "loads", server->config_loads);
	yyjson_mut_val *list = yyjson_mut_obj_add_arr(doc, config, "errors");
	for (int i = 0; i < errors->count && i < SHALE_MAX_CONFIG_ERRORS; i++) {
		yyjson_mut_arr_append(list, shale_text_value(doc, errors->text[i]));
	}
	yyjson_mut_obj_add_int(doc, config, "error_count", errors->count);
	return config;
}
