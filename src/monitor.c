#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shale.h"

void shale_monitor_init_single(struct shale_server *server) {
	server->desktop.monitor = &server->monitor;
	server->desktop.prev = NULL;
	server->desktop.next = NULL;

	server->monitor.output = NULL;
	server->monitor.rectangle = server->layout_box;
	server->monitor.desk = &server->desktop;
	server->monitor.desk_head = &server->desktop;
	server->monitor.desk_tail = &server->desktop;
	server->monitor.prev = NULL;
	server->monitor.next = NULL;

	server->mon = &server->monitor;
	server->mon_head = &server->monitor;
	server->mon_tail = &server->monitor;
}

struct shale_monitor *shale_focused_monitor(struct shale_server *server) {
	return server->mon != NULL ? server->mon : &server->monitor;
}

struct shale_desktop *shale_focused_desktop(struct shale_server *server) {
	struct shale_monitor *m = shale_focused_monitor(server);
	if (m != NULL && m->desk != NULL) {
		return m->desk;
	}
	return &server->desktop;
}

static struct shale_desktop *make_desktop(struct shale_server *server, const char *name) {
	struct shale_desktop *d = calloc(1, sizeof(*d));
	d->id = ++server->next_desktop_id;
	snprintf(d->name, sizeof(d->name), "%s", name != NULL ? name : "Desktop");
	d->layout = DESKTOP_TILED;
	return d;
}

struct shale_desktop *shale_monitor_add_desktop(struct shale_server *server,
		struct shale_monitor *m, const char *name) {
	struct shale_desktop *d = make_desktop(server, name);
	d->monitor = m;
	if (m->desk_head == NULL) {
		m->desk = d;
		m->desk_head = d;
		m->desk_tail = d;
	} else {
		m->desk_tail->next = d;
		d->prev = m->desk_tail;
		m->desk_tail = d;
	}
	return d;
}

static bool remove_empty_desktop(struct shale_monitor *m, struct shale_desktop *d,
		char *err, size_t errlen) {
	if (d->root != NULL) {
		snprintf(err, errlen, "desktop '%s' is not empty, cannot remove",
			d->name[0] != '\0' ? d->name : "0");
		return false;
	}
	if (d == m->desk) {
		m->desk = d->prev != NULL ? d->prev : d->next;
	}
	if (d->prev != NULL) {
		d->prev->next = d->next;
	} else {
		m->desk_head = d->next;
	}
	if (d->next != NULL) {
		d->next->prev = d->prev;
	} else {
		m->desk_tail = d->prev;
	}
	free(d);
	return true;
}

bool shale_monitor_reset_desktops(struct shale_server *server,
		struct shale_monitor *m, const char names[][64], int name_count,
		char *err, size_t errlen) {
	if (name_count <= 0) {
		snprintf(err, errlen, "monitor reset-desktops requires at least one desktop");
		return false;
	}

	struct shale_desktop *d = m->desk_head;
	for (int i = 0; i < name_count; i++) {
		if (d == NULL) {
			shale_monitor_add_desktop(server, m, names[i]);
		} else {
			snprintf(d->name, sizeof(d->name), "%s", names[i]);
			d = d->next;
		}
	}

	while (d != NULL) {
		struct shale_desktop *next = d->next;
		if (!remove_empty_desktop(m, d, err, errlen)) {
			return false;
		}
		d = next;
	}

	if (m->desk == NULL) {
		m->desk = m->desk_head;
	}
	return true;
}

static void set_desktop_visible(struct shale_desktop *d, bool visible) {
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
			n = shale_next_leaf(n, d->root)) {
		if (n->client != NULL) {
			wlr_scene_node_set_enabled(&n->client->scene_tree->node, visible);
		}
	}
}

bool shale_desktop_focus(struct shale_server *server, struct shale_desktop *d) {
	if (d == NULL || d->monitor == NULL) {
		return false;
	}
	struct shale_monitor *m = d->monitor;
	if (m->desk == d) {
		return true;
	}
	if (m->desk != NULL) {
		set_desktop_visible(m->desk, false);
	}
	m->desk = d;
	set_desktop_visible(d, true);
	server->mon = m;
	shale_tree_relayout(server);
	return true;
}

bool shale_desktop_remove(struct shale_server *server, struct shale_desktop *d,
		char *err, size_t errlen) {
	if (d == NULL || d->monitor == NULL) {
		snprintf(err, errlen, "no such desktop");
		return false;
	}
	struct shale_monitor *m = d->monitor;
	if (d == &server->desktop) {
		snprintf(err, errlen, "cannot remove initial desktop yet");
		return false;
	}
	if (d->root != NULL) {
		snprintf(err, errlen, "desktop '%s' is not empty, cannot remove",
			d->name[0] != '\0' ? d->name : "0");
		return false;
	}
	if (d->prev == NULL && d->next == NULL) {
		snprintf(err, errlen, "cannot remove the only desktop");
		return false;
	}
	if (m->desk == d) {
		m->desk = d->prev != NULL ? d->prev : d->next;
	}
	if (d->prev != NULL) {
		d->prev->next = d->next;
	} else {
		m->desk_head = d->next;
	}
	if (d->next != NULL) {
		d->next->prev = d->prev;
	} else {
		m->desk_tail = d->prev;
	}
	free(d);
	server->mon = m;
	shale_tree_relayout(server);
	return true;
}
