// SPDX-License-Identifier: BSD-2-Clause
#include <wlr/util/edges.h>
#include <string.h>

#include "ipc.h"

const struct ipc_name ipc_node_states[] = {
    {SHALE_WINDOW_TILED, "tiled"},	 {SHALE_WINDOW_PSEUDO_TILED, "pseudo_tiled"},
    {SHALE_WINDOW_FLOATING, "floating"}, {IPC_FULLSCREEN, "fullscreen"},
    {IPC_MAXIMIZED, "maximized"},	 {0, NULL},
};

const struct ipc_name ipc_window_states[] = {
    {SHALE_WINDOW_TILED, "tiled"},
    {SHALE_WINDOW_PSEUDO_TILED, "pseudo_tiled"},
    {SHALE_WINDOW_FLOATING, "floating"},
    {SHALE_WINDOW_SCRATCHPAD, "scratchpad"},
    {0, NULL},
};

const struct ipc_name ipc_levels[] = {{SHALE_LEVEL_BELOW, "below"},
				      {SHALE_LEVEL_NORMAL, "normal"},
				      {SHALE_LEVEL_ABOVE, "above"},
				      {0, NULL}};

const struct ipc_name ipc_node_flags[] = {
    {SHALE_WINDOW_FLAG_MINIMIZED, "minimized"},
    {SHALE_WINDOW_FLAG_STICKY, "sticky"},
    {SHALE_WINDOW_FLAG_PROTECTED, "protected"},
    {SHALE_WINDOW_FLAG_MARKED, "marked"},
    {SHALE_WINDOW_FLAG_URGENT, "urgent"},
    {SHALE_WINDOW_FLAG_BORDERLESS, "borderless"},
    {0, NULL},
};

const struct ipc_name ipc_dirs[] = {{SHALE_WEST, "west"},
				    {SHALE_EAST, "east"},
				    {SHALE_NORTH, "north"},
				    {SHALE_SOUTH, "south"},
				    {0, NULL}};

/* The sides of -z: the directions of every other command, and the names of bspc. */
const struct ipc_name ipc_edges[] = {
    {WLR_EDGE_LEFT, "west"},	{WLR_EDGE_RIGHT, "east"},    {WLR_EDGE_TOP, "north"},
    {WLR_EDGE_BOTTOM, "south"}, {WLR_EDGE_LEFT, "left"},     {WLR_EDGE_RIGHT, "right"},
    {WLR_EDGE_TOP, "top"},	{WLR_EDGE_BOTTOM, "bottom"}, {0, NULL}};

const struct ipc_name ipc_layouts[] = {{SHALE_LAYOUT_TREE, "tree"},
				       {SHALE_LAYOUT_MONOCLE, "monocle"},
				       {SHALE_LAYOUT_COLUMNS, "columns"},
				       {SHALE_LAYOUT_CANVAS, "canvas"},
				       {0, NULL}};

const struct ipc_name ipc_vrr_settings[] = {
    {SHALE_VRR_OFF, "off"}, {SHALE_VRR_ON, "on"}, {SHALE_VRR_FULLSCREEN, "fullscreen"}, {0, NULL}};

const struct ipc_name ipc_filters[] = {
    {FILT_FLOATING, "floating"},   {FILT_TILED, "tiled"},
    {FILT_MINIMIZED, "minimized"}, {FILT_URGENT, "urgent"},
    {FILT_CELL, "cell"},	   {FILT_WINDOW, "window"},
    {FILT_STICKY, "sticky"},	   {FILT_PROTECTED, "protected"},
    {FILT_MARKED, "marked"},	   {0, NULL},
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
