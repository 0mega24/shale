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
