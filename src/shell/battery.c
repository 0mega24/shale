// SPDX-License-Identifier: BSD-2-Clause
/* Whether the session runs on battery. udev tells of each change, so nothing looks at a clock. */
#include <dirent.h>
#include <libudev.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shale.h"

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

/* A plug tells it at once, and the battery some seconds later. Without a plug in the list, as with
 * some USB-C, the battery alone knows. The battery of a mouse has the scope Device. */
static bool look_at_supplies(void) {
	const char *folder = getenv("SHALE_POWER_SUPPLY_DIR"); /* of the tests */
	folder = folder != NULL ? folder : "/sys/class/power_supply";
	DIR *supplies = opendir(folder);
	bool battery = false, drains = false, plug = false, online = false;
	for (struct dirent *entry; supplies != NULL && (entry = readdir(supplies)) != NULL;) {
		char type[32], word[32];
		read_word(folder, entry->d_name, "type", type);
		if (strcmp(type, "Mains") == 0) {
			read_word(folder, entry->d_name, "online", word);
			plug = true;
			online = online || strcmp(word, "1") == 0;
		} else if (strcmp(type, "Battery") == 0) {
			read_word(folder, entry->d_name, "scope", word);
			if (strcmp(word, "Device") != 0) {
				battery = true;
				read_word(folder, entry->d_name, "status", word);
				drains = drains || strcmp(word, "Discharging") == 0;
			}
		}
	}
	if (supplies != NULL) {
		closedir(supplies);
	}
	return battery && (plug ? !online : drains);
}

static int supply_changed(int fd, uint32_t mask, void *data) {
	(void)fd, (void)mask;
	struct shale_server *server = data;
	struct udev_device *device;
	while ((device = udev_monitor_receive_device(server->battery.monitor)) != NULL) {
		udev_device_unref(device);
	}
	bool now = look_at_supplies();
	if (now != server->battery.in_use) {
		server->battery.in_use = now;
		shale_events_changed(server, SHALE_EVENTS_SESSION);
		shale_idle_power_changed(server);
		shale_border_turn_start(server);
	}
	return 0;
}

void shale_battery_init(struct shale_server *server) {
	struct shale_battery *battery = &server->battery;
	battery->in_use = look_at_supplies();
	struct udev *udev = udev_new();
	if (udev == NULL) {
		return;
	}
	battery->monitor = udev_monitor_new_from_netlink(udev, "udev");
	udev_unref(udev); /* the monitor keeps it */
	if (battery->monitor == NULL ||
	    udev_monitor_filter_add_match_subsystem_devtype(battery->monitor, "power_supply",
							    NULL) < 0 ||
	    udev_monitor_enable_receiving(battery->monitor) < 0) {
		shale_log_warn("no udev events: on_battery keeps its current value");
		return;
	}
	battery->source = wl_event_loop_add_fd(wl_display_get_event_loop(server->wl_display),
					       udev_monitor_get_fd(battery->monitor),
					       WL_EVENT_READABLE, supply_changed, server);
}

void shale_battery_finish(struct shale_server *server) {
	if (server->battery.source != NULL) {
		wl_event_source_remove(server->battery.source);
	}
	udev_monitor_unref(server->battery.monitor);
}
