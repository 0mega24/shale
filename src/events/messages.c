// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#include "events.h"
#include "ipc/strbuf.h"

/* The kinds that a client gets, in the order of the message. */
static const enum shale_record_kind sent_kinds[] = {
    SHALE_RECORD_MONITOR, SHALE_RECORD_WORKSPACE, SHALE_RECORD_SUBSPACE,   SHALE_RECORD_WINDOW,
    SHALE_RECORD_TAB,	  SHALE_RECORD_CARD,	  SHALE_RECORD_FOCUS,	   SHALE_RECORD_THUMBNAIL,
    SHALE_RECORD_STACK,	  SHALE_RECORD_OVERVIEW,  SHALE_RECORD_PICK_PLACE, SHALE_RECORD_SESSION,
    SHALE_RECORD_DEVICE};

#define SENT_KINDS (sizeof(sent_kinds) / sizeof(sent_kinds[0]))

static char *finish_message(yyjson_mut_doc *doc, size_t *length) {
	char *line = yyjson_mut_write(doc, YYJSON_WRITE_NEWLINE_AT_END, length);
	yyjson_mut_doc_free(doc);
	if (line == NULL) {
		shale_log_error("events: no memory for a message");
		abort();
	}
	return line;
}

static yyjson_mut_val *start_message(yyjson_mut_doc *doc, const char *type) {
	yyjson_mut_val *root = yyjson_mut_obj(doc);
	yyjson_mut_doc_set_root(doc, root);
	yyjson_mut_obj_add_str(doc, root, "type", type);
	return root;
}

char *shale_hello_message(size_t *length) {
	yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
	yyjson_mut_val *root = start_message(doc, "hello");
	yyjson_mut_obj_add_uint(doc, root, "protocol", 3);
	yyjson_mut_obj_add_str(doc, root, "version", SHALE_VERSION);
	return finish_message(doc, length);
}

char *shale_error_message(const char *message, size_t *length) {
	yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
	yyjson_mut_obj_add_str(doc, start_message(doc, "error"), "message", message);
	return finish_message(doc, length);
}

static const char replacement[] = {'\xef', '\xbf', '\xbd'}; /* U+FFFD */

/* Invalid bytes become U+FFFD, a cut character one, as in the answers of shalec. valid: space for
 * three times the text. */
static yyjson_mut_val *valid_value(yyjson_mut_doc *doc, const char *text, char *valid) {
	const unsigned char *s = (const unsigned char *)text;
	size_t used = 0;
	while (*s != '\0') {
		size_t bad = 0;
		size_t length = shale_utf8_length(s, &bad);
		if (length == 0) {
			memcpy(valid + used, replacement, sizeof(replacement));
			used += sizeof(replacement);
			s += bad;
			continue;
		}
		memcpy(valid + used, s, length);
		used += length;
		s += length;
	}
	return yyjson_mut_strncpy(doc, valid, used);
}

/* A client can set any bytes as its title. */
yyjson_mut_val *shale_text_value(yyjson_mut_doc *doc, const char *text) {
	char cut[SHALE_PROTOCOL_STRING_MAX + 1],
	    valid[SHALE_PROTOCOL_STRING_MAX * sizeof(replacement)];
	return valid_value(doc, shale_protocol_string(text, cut), valid);
}

yyjson_mut_doc *shale_done_message(yyjson_val *id, bool ok, const char *text) {
	yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
	yyjson_mut_val *root = start_message(doc, "done");
	yyjson_mut_val *copy = yyjson_val_mut_copy(doc, id); /* NULL when there is none */
	if (copy == NULL) {
		copy = yyjson_mut_null(doc);
	}
	yyjson_mut_obj_add_val(doc, root, "id", copy);
	yyjson_mut_obj_add_bool(doc, root, "ok", ok);
	const char *key = "error";
	if (ok) {
		key = "output";
	}
	char *space = shale_xmalloc(strlen(text) * sizeof(replacement) + 1);
	yyjson_mut_obj_add_val(doc, root, key, valid_value(doc, text, space));
	free(space);
	return doc;
}

char *shale_done_line(yyjson_mut_doc *doc, uint64_t revision, size_t *length) {
	yyjson_mut_obj_add_uint(doc, yyjson_mut_doc_get_root(doc), "revision", revision);
	return finish_message(doc, length);
}

bool shale_is_text(const char *bytes) {
	size_t length = 1, bad;
	for (const char *s = bytes; *s != '\0' && length > 0; s += length) {
		length = shale_utf8_length((const unsigned char *)s, &bad);
	}
	return length > 0;
}

static yyjson_mut_val *box_value(yyjson_mut_doc *doc, const struct wlr_box *box) {
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_int(doc, object, "x", box->x);
	yyjson_mut_obj_add_int(doc, object, "y", box->y);
	yyjson_mut_obj_add_int(doc, object, "width", box->width);
	yyjson_mut_obj_add_int(doc, object, "height", box->height);
	return object;
}

static yyjson_mut_val *vrr_value(yyjson_mut_doc *doc, const struct shale_vrr_state *vrr) {
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_bool(doc, object, "supported", vrr->supported);
	yyjson_mut_obj_add_str(doc, object, "setting",
			       ipc_name_of(ipc_vrr_settings, (int)vrr->setting, "off"));
	yyjson_mut_obj_add_bool(doc, object, "active", vrr->active);
	return object;
}

static yyjson_mut_val *mode_value(yyjson_mut_doc *doc, const struct shale_mode *mode) {
	if (mode->width == 0) {
		return yyjson_mut_null(doc);
	}
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_int(doc, object, "width", mode->width);
	yyjson_mut_obj_add_int(doc, object, "height", mode->height);
	yyjson_mut_obj_add_val(doc, object, "refresh_rate",
			       mode->refresh > 0 ? yyjson_mut_real(doc, mode->refresh / 1000.0)
						 : yyjson_mut_null(doc));
	return object;
}

static yyjson_mut_val *flags_value(yyjson_mut_doc *doc, const struct ipc_name *words,
				   unsigned int flags) {
	yyjson_mut_val *list = yyjson_mut_arr(doc);
	for (const struct ipc_name *word = words; word->name != NULL; word++) {
		if (flags & (unsigned int)word->value) {
			yyjson_mut_arr_add_str(doc, list, word->name);
		}
	}
	return list;
}

static yyjson_mut_val *ids_value(yyjson_mut_doc *doc, const char *ids) {
	yyjson_mut_val *list = yyjson_mut_arr(doc);
	while (*ids != '\0') {
		char *end;
		yyjson_mut_arr_add_uint(doc, list, strtoul(ids, &end, 10));
		ids = end + (*end == ',');
	}
	return list;
}

static yyjson_mut_val *next_value(yyjson_mut_doc *doc, const struct ipc_name *keys,
				  const struct wlr_box *boxes) {
	yyjson_mut_val *list = yyjson_mut_arr(doc);
	for (const struct ipc_name *key = keys; key->name != NULL; key++) {
		if (!wlr_box_empty(&boxes[key->value])) {
			yyjson_mut_val *entry = yyjson_mut_arr_add_obj(doc, list);
			yyjson_mut_obj_add_str(doc, entry, "key", key->name);
			yyjson_mut_obj_add_val(doc, entry, "box",
					       box_value(doc, &boxes[key->value]));
		}
	}
	return list;
}

/* KEY=VALUE KEY=VALUE */
static yyjson_mut_val *options_value(yyjson_mut_doc *doc, const char *options) {
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	for (const char *at = options; at != NULL && *at != '\0';) {
		const size_t key = strcspn(at, "="), length = strcspn(at, " ");
		yyjson_mut_obj_add(object, yyjson_mut_strncpy(doc, at, key),
				   yyjson_mut_strncpy(doc, at + key + 1, length - key - 1));
		at += length + (at[length] == ' ');
	}
	return object;
}

static yyjson_mut_val *field_value(yyjson_mut_doc *doc, const struct shale_events *events,
				   const struct shale_record_field *field, const void *at) {
	switch (field->kind) {
	case SHALE_FIELD_TEXT:
		return shale_text_value(doc, *(const char *const *)at);
	case SHALE_FIELD_NAME:
		return *(const char *const *)at != NULL
			   ? shale_text_value(doc, *(const char *const *)at)
			   : yyjson_mut_null(doc);
	case SHALE_FIELD_OPTIONS:
		return options_value(doc, *(const char *const *)at);
	case SHALE_FIELD_IDS:
		return ids_value(doc, *(const char *const *)at);
	case SHALE_FIELD_ID:
		if (*(const uint32_t *)at == 0) {
			return yyjson_mut_null(doc);
		}
		return yyjson_mut_uint(doc, *(const uint32_t *)at);
	case SHALE_FIELD_NUMBER:
		return yyjson_mut_uint(doc, *(const uint32_t *)at);
	case SHALE_FIELD_SCALE:
		return yyjson_mut_float(doc, *(const float *)at);
	case SHALE_FIELD_BOOL:
		return yyjson_mut_bool(doc, *(const bool *)at);
	case SHALE_FIELD_BOX:
		return box_value(doc, at);
	case SHALE_FIELD_NEXT:
		return next_value(doc, field->words, at);
	case SHALE_FIELD_TRANSFORM:
		return yyjson_mut_str(
		    doc, shale_output_transform_name(*(const enum wl_output_transform *)at));
	case SHALE_FIELD_VRR:
		return vrr_value(doc, at);
	case SHALE_FIELD_MODE:
		return mode_value(doc, at);
	case SHALE_FIELD_WORD:
		return yyjson_mut_str(doc, ipc_name_of(field->words, *(const int *)at, ""));
	case SHALE_FIELD_FLAGS:
		return flags_value(doc, field->words, *(const unsigned int *)at);
	case SHALE_FIELD_IDLE:
		return shale_idle_value(doc, events->server);
	case SHALE_FIELD_CHAIN:
		return shale_chain_value(doc, events->server);
	case SHALE_FIELD_KEYBOARD:
		return shale_keyboard_value(doc, events->server, at);
	case SHALE_FIELD_CONFIG:
		return shale_config_value(doc, events->server);
	}
	return NULL;
}

yyjson_mut_val *shale_record_value(yyjson_mut_doc *doc, const struct shale_events *events,
				   const struct shale_record_type *type,
				   const struct shale_record *record) {
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	if (!type->single) {
		yyjson_mut_obj_add_uint(doc, object, "id", record->id);
	}
	for (size_t i = 0; i < type->field_count; i++) {
		const struct shale_record_field *field = &type->fields[i];
		yyjson_mut_obj_add_val(
		    doc, object, field->name,
		    field_value(doc, events, field, (const char *)record + field->offset));
	}
	return object;
}

/* A NULL value says that the object is gone. */
static void add_entry(yyjson_mut_doc *doc, yyjson_mut_val *map, uint32_t id,
		      yyjson_mut_val *value) {
	char key[16];
	snprintf(key, sizeof(key), "%u", id);
	yyjson_mut_obj_add(map, yyjson_mut_strcpy(doc, key), value);
}

/* The map of a kind, or its one record, null for none. */
static void add_kind(yyjson_mut_doc *doc, yyjson_mut_val *root,
		     const struct shale_record_type *type, yyjson_mut_val *map) {
	if (type->single) {
		yyjson_mut_val *value = yyjson_mut_obj_get(map, "1");
		if (value == NULL) {
			value = yyjson_mut_null(doc);
		}
		yyjson_mut_obj_add(root, yyjson_mut_str(doc, type->name), value);
		return;
	}
	char key[32];
	snprintf(key, sizeof(key), "%ss", type->name);
	yyjson_mut_obj_add(root, yyjson_mut_strcpy(doc, key), map);
}

char *shale_full_message(const struct shale_events *events, size_t *length) {
	yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
	yyjson_mut_val *root = start_message(doc, "full");
	yyjson_mut_obj_add_uint(doc, root, "revision", events->revision);
	for (size_t k = 0; k < SENT_KINDS; k++) {
		const struct shale_record_type *type = &shale_record_types[sent_kinds[k]];
		const struct shale_records *records = &events->records[sent_kinds[k]];
		yyjson_mut_val *map = yyjson_mut_obj(doc);
		for (size_t i = 0; i < records->count; i++) {
			const struct shale_record *record = shale_records_row(records, i);
			add_entry(doc, map, record->id,
				  shale_record_value(doc, events, type, record));
		}
		add_kind(doc, root, type, map);
	}
	return finish_message(doc, length);
}

char *shale_patch_message(const struct shale_events *events, uint64_t since,
			  const struct shale_known_ids *known, size_t *length) {
	yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
	yyjson_mut_val *root = start_message(doc, "patch");
	yyjson_mut_obj_add_uint(doc, root, "revision", events->revision);
	bool empty = true;
	for (size_t k = 0; k < SENT_KINDS; k++) {
		const struct shale_record_type *type = &shale_record_types[sent_kinds[k]];
		const struct shale_records *records = &events->records[sent_kinds[k]];
		const struct shale_known_ids *ids = &known[sent_kinds[k]];
		yyjson_mut_val *map = yyjson_mut_obj(doc);
		for (size_t i = 0; i < records->count; i++) {
			const struct shale_record *record = shale_records_row(records, i);
			if (record->revision > since) {
				add_entry(doc, map, record->id,
					  shale_record_value(doc, events, type, record));
			}
		}
		size_t next = 0;
		for (size_t i = 0; i < ids->count; i++) {
			if (shale_records_find(records, ids->ids[i], &next) == NULL) {
				add_entry(doc, map, ids->ids[i], yyjson_mut_null(doc));
			}
		}
		if (yyjson_mut_obj_size(map) > 0) {
			add_kind(doc, root, type, map);
			empty = false;
		}
	}
	if (empty) {
		yyjson_mut_doc_free(doc);
		return NULL;
	}
	return finish_message(doc, length);
}

void shale_known_ids_update(const struct shale_events *events, struct shale_known_ids *known) {
	for (size_t k = 0; k < SENT_KINDS; k++) {
		const struct shale_records *records = &events->records[sent_kinds[k]];
		struct shale_known_ids *ids = &known[sent_kinds[k]];
		if (records->count > ids->capacity) {
			ids->capacity = records->capacity;
			ids->ids = shale_xrealloc(ids->ids, ids->capacity * sizeof(*ids->ids));
		}
		ids->count = records->count;
		for (size_t i = 0; i < records->count; i++) {
			const struct shale_record *record = shale_records_row(records, i);
			ids->ids[i] = record->id;
		}
	}
}

void shale_known_ids_finish(struct shale_known_ids *known) {
	for (int kind = 0; kind < SHALE_RECORD_KINDS; kind++) {
		free(known[kind].ids);
	}
}
