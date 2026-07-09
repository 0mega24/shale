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
