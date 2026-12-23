// SPDX-License-Identifier: BSD-2-Clause
#include <string.h>

#include "ipc.h"

const struct ipc_name ipc_node_states[] = {
    {NODE_TILED, "tiled"},
    {NODE_PSEUDO_TILED, "pseudo_tiled"},
    {NODE_FLOATING, "floating"},
    {NODE_FULLSCREEN, "fullscreen"},
    {0, NULL},
};

const struct ipc_name ipc_layers[] = {
    {LAYER_BELOW, "below"}, {LAYER_NORMAL, "normal"}, {LAYER_ABOVE, "above"}, {0, NULL}};

const struct ipc_name ipc_node_flags[] = {
    {NODE_FLAG_HIDDEN, "hidden"},
    {NODE_FLAG_STICKY, "sticky"},
    {NODE_FLAG_LOCKED, "locked"},
    {NODE_FLAG_MARKED, "marked"},
    {NODE_FLAG_URGENT, "urgent"},
    {NODE_FLAG_BORDERLESS, "borderless"},
    {0, NULL},
};

const struct ipc_name ipc_dirs[] = {
    {DIR_WEST, "west"}, {DIR_EAST, "east"}, {DIR_NORTH, "north"}, {DIR_SOUTH, "south"}, {0, NULL}};

const struct ipc_name ipc_layouts[] = {
    {DESKTOP_TILED, "tiled"}, {DESKTOP_MONOCLE, "monocle"}, {0, NULL}};

const struct ipc_name ipc_vrr_settings[] = {
    {SHALE_VRR_OFF, "off"}, {SHALE_VRR_ON, "on"}, {SHALE_VRR_FULLSCREEN, "fullscreen"}, {0, NULL}};

const struct ipc_name ipc_role_policies[] = {
    {ROLE_POLICY_PARK, "park"},
    {ROLE_POLICY_COLLAPSE, "collapse"},
    {ROLE_POLICY_MOVE_TO_FALLBACK, "move_to_fallback"},
    {0, NULL},
};

const struct ipc_name ipc_filters[] = {
    {FILT_FLOATING, "floating"}, {FILT_TILED, "tiled"},
    {FILT_HIDDEN, "hidden"},	 {FILT_URGENT, "urgent"},
    {FILT_LEAF, "leaf"},	 {FILT_WINDOW, "window"},
    {FILT_STICKY, "sticky"},	 {FILT_LOCKED, "locked"},
    {FILT_MARKED, "marked"},	 {0, NULL},
};

const struct ipc_name ipc_event_types[] = {
    {EVENT_MONITOR_CONNECT, "monitor_connect"},
    {EVENT_MONITOR_DISCONNECT, "monitor_disconnect"},
    {EVENT_MONITOR_FOCUS, "monitor_focus"},
    {EVENT_MONITOR_PRIMARY, "monitor_primary"},
    {EVENT_MONITOR_GEOMETRY, "monitor_geometry"},
    {EVENT_DESKTOP_FOCUS, "desktop_focus"},
    {EVENT_DESKTOP_LAYOUT, "desktop_layout"},
    {EVENT_NODE_ADD, "node_add"},
    {EVENT_NODE_REMOVE, "node_remove"},
    {EVENT_NODE_SWAP, "node_swap"},
    {EVENT_NODE_TRANSFER, "node_transfer"},
    {EVENT_NODE_FOCUS, "node_focus"},
    {EVENT_NODE_ACTIVATE, "node_activate"},
    {EVENT_NODE_PRESEL, "node_presel"},
    {EVENT_NODE_STACK, "node_stack"},
    {EVENT_NODE_GEOMETRY, "node_geometry"},
    {EVENT_NODE_STATE, "node_state"},
    {EVENT_NODE_FLAG, "node_flag"},
    {EVENT_POINTER_ACTION, "pointer_action"},
    {EVENT_REPORT, "report"},
    {EVENT_CONFIG_RELOAD_ERROR, "config_reload_error"},
    {EVENT_IDLE_STATE, "idle_state"},
    {EVENT_ROLE_PARK, "role_park"},
    {EVENT_ROLE_COLLAPSE, "role_collapse"},
    {EVENT_ROLE_RESTORE, "role_restore"},
    {0, NULL},
};

const char *ipc_name_of(const struct ipc_name *table, int value, const char *fallback) {
	for (const struct ipc_name *e = table; e->name != NULL; e++) {
		if (e->value == value) {
			return e->name;
		}
	}
	return fallback;
}

bool ipc_value_of(const struct ipc_name *table, const char *name, int *value) {
	for (const struct ipc_name *e = table; e->name != NULL; e++) {
		if (strcmp(e->name, name) == 0) {
			*value = e->value;
			return true;
		}
	}
	return false;
}
