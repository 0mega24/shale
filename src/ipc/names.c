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
    {SHALE_LAYOUT_TREE, "tiled"}, {SHALE_LAYOUT_MONOCLE, "monocle"}, {0, NULL}};

const struct ipc_name ipc_vrr_settings[] = {
    {SHALE_VRR_OFF, "off"}, {SHALE_VRR_ON, "on"}, {SHALE_VRR_FULLSCREEN, "fullscreen"}, {0, NULL}};

const struct ipc_name ipc_filters[] = {
    {FILT_FLOATING, "floating"}, {FILT_TILED, "tiled"},
    {FILT_HIDDEN, "hidden"},	 {FILT_URGENT, "urgent"},
    {FILT_LEAF, "leaf"},	 {FILT_WINDOW, "window"},
    {FILT_STICKY, "sticky"},	 {FILT_LOCKED, "locked"},
    {FILT_MARKED, "marked"},	 {0, NULL},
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
