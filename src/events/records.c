// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_output.h>

#include "events/records.h"

void *shale_records_add(struct shale_records *records, uint32_t id) {
	if (records->count == records->capacity) {
		records->capacity = records->capacity == 0 ? 16 : records->capacity * 2;
		records->rows = shale_xrealloc(records->rows, records->capacity * records->size);
	}
	void *row = (char *)records->rows + records->count++ * records->size;
	memset(row, 0, records->size);
	((struct shale_record *)row)->id = id;
	return row;
}

void *shale_records_row(const struct shale_records *records, size_t i) {
	return (char *)records->rows + i * records->size;
}

void *shale_records_find(const struct shale_records *records, uint32_t id, size_t *next) {
	for (size_t n = 0; n < records->count; n++, (*next)++) {
		if (*next >= records->count) {
			*next = 0;
		}
		struct shale_record *row = shale_records_row(records, *next);
		if (row->id == id) {
			(*next)++;
			return row;
		}
	}
	return NULL;
}

static const char *text(const char *s) { return s != NULL ? s : ""; }

static void collect_screens(struct shale_server *server, const struct shale_records *was,
			    struct shale_records *now) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		struct shale_screen_record *r = shale_records_add(now, m->id);
		r->identity = m->identity;
		r->connector = m->connector;
		r->name = m->name;
		r->role = m->role;
		r->connected = shale_monitor_live(m);
		if (m->output != NULL) {
			r->box = m->rectangle;
			r->area = shale_monitor_content_rect(m);
			r->scale = m->output->wlr_output->scale;
			r->transform = m->output->wlr_output->transform;
			continue;
		}
		const struct shale_screen_record *old = was->rows;
		for (size_t i = 0; i < was->count; i++) {
			if (old[i].head.id == m->id) {
				r->box = old[i].box;
				r->area = old[i].area;
				r->scale = old[i].scale;
				r->transform = old[i].transform;
			}
		}
	}
}

static void collect_group(struct shale_workspace_group *group, void *data) {
	struct shale_workspace_record *r =
	    shale_records_add(data, shale_workspace_group_get_id(group));
	r->name = shale_workspace_group_get_name(group);
}

static void collect_workspaces(struct shale_server *server, const struct shale_records *was,
			       struct shale_records *now) {
	(void)was;
	shale_workspace_group_for_each(server, collect_group, now);
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			if (shale_desktop_workspace(server, d) == d->id) {
				struct shale_workspace_record *r = shale_records_add(now, d->id);
				r->name = d->name;
			}
		}
	}
}

static void collect_sections(struct shale_server *server, const struct shale_records *was,
			     struct shale_records *now) {
	(void)was;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		uint32_t order = 0;
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			struct shale_section_record *r = shale_records_add(now, d->id);
			r->workspace = shale_desktop_workspace(server, d);
			r->screen = shale_monitor_live(m) ? m->id : 0;
			r->order = order++;
			r->name = d->name;
			r->layout = d->layout;
			r->shown = d == m->desk && r->screen != 0;
		}
	}
}

static enum shale_window_record_mode mode_of(const struct shale_node *n) {
	switch (n->state) {
	case NODE_TILED:
		return SHALE_MODE_TILED;
	case NODE_PSEUDO_TILED:
		return SHALE_MODE_PSEUDO_TILED;
	case NODE_FLOATING:
		return SHALE_MODE_FLOATING;
	case NODE_FULLSCREEN: /* the one that it returns to */
		return n->fullscreen_from_tiled ? SHALE_MODE_TILED : SHALE_MODE_FLOATING;
	}
	return SHALE_MODE_TILED;
}

bool shale_window_record_read(struct shale_toplevel *toplevel, struct shale_window_record *r) {
	const struct shale_node *n = toplevel->node;
	if (n == NULL && toplevel->scratchpad_entry == NULL) {
		return false; /* not mapped */
	}
	memset(r, 0, sizeof(*r)); /* records are compared as bytes, so no padding may differ */
	r->head.id = toplevel->id;
	r->title = text(shale_toplevel_title(toplevel));
	r->app_id = text(shale_toplevel_app_id(toplevel));
	r->maximized = toplevel->maximized;
	if (n == NULL) {
		r->mode = SHALE_MODE_SCRATCH;
		r->box = toplevel->scratchpad_box;
		r->layer = toplevel->scratchpad_entry->layer;
		r->flags = toplevel->scratchpad_entry->flags;
		return true;
	}
	const struct shale_desktop *d = shale_toplevel_desktop(toplevel);
	r->section = d != NULL ? d->id : 0;
	r->node = n->id;
	r->mode = mode_of(n);
	r->fullscreen = n->state == NODE_FULLSCREEN;
	r->box = n->rectangle;
	r->layer = n->layer;
	r->flags = n->flags;
	return true;
}

static void collect_windows(struct shale_server *server, const struct shale_records *was,
			    struct shale_records *now) {
	(void)was;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		struct shale_window_record r;
		if (shale_window_record_read(toplevel, &r)) {
			memcpy(shale_records_add(now, r.head.id), &r, sizeof(r));
		}
	}
}

#define FIELD(type, member) {#member, offsetof(type, member), sizeof(((type *)NULL)->member), false}
#define TEXT(type, member) {#member, offsetof(type, member), sizeof(const char *), true}

static const struct shale_record_field screen_fields[] = {
    TEXT(struct shale_screen_record, identity),	  TEXT(struct shale_screen_record, connector),
    TEXT(struct shale_screen_record, name),	  TEXT(struct shale_screen_record, role),
    FIELD(struct shale_screen_record, connected), FIELD(struct shale_screen_record, box),
    FIELD(struct shale_screen_record, area),	  FIELD(struct shale_screen_record, scale),
    FIELD(struct shale_screen_record, transform),
};
static const struct shale_record_field workspace_fields[] = {
    TEXT(struct shale_workspace_record, name),
};
static const struct shale_record_field section_fields[] = {
    TEXT(struct shale_section_record, name),	FIELD(struct shale_section_record, workspace),
    FIELD(struct shale_section_record, screen), FIELD(struct shale_section_record, order),
    FIELD(struct shale_section_record, layout), FIELD(struct shale_section_record, shown),
};
static const struct shale_record_field window_fields[] = {
    TEXT(struct shale_window_record, title),	  TEXT(struct shale_window_record, app_id),
    FIELD(struct shale_window_record, section),	  FIELD(struct shale_window_record, node),
    FIELD(struct shale_window_record, mode),	  FIELD(struct shale_window_record, fullscreen),
    FIELD(struct shale_window_record, maximized), FIELD(struct shale_window_record, box),
    FIELD(struct shale_window_record, layer),	  FIELD(struct shale_window_record, flags),
};

#define TYPE(word)                                                                                 \
	{#word, sizeof(struct shale_##word##_record), word##_fields,                               \
	 sizeof(word##_fields) / sizeof(word##_fields[0]), collect_##word##s}

const struct shale_record_type shale_record_types[SHALE_RECORD_KINDS] = {
    [SHALE_RECORD_SCREEN] = TYPE(screen),
    [SHALE_RECORD_WORKSPACE] = TYPE(workspace),
    [SHALE_RECORD_SECTION] = TYPE(section),
    [SHALE_RECORD_WINDOW] = TYPE(window),
};
