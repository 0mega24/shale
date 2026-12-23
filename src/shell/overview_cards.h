// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_OVERVIEW_CARDS_H
#define SHALE_OVERVIEW_CARDS_H

#include "shale.h"

struct shale_overview_card {
	struct wl_list link;
	uint32_t node_id, subspace_id, monitor_id;
	uint32_t window_id; /* the window that it asks to draw; 0: none yet */
	struct wlr_scene_tree *tree, *preview;
	struct wlr_scene_rect *highlight;
	struct wlr_scene_shadow *shadow;
	struct wlr_scene_buffer *icon;
	struct wl_list buffers;
	struct wlr_box source, target, current, transition_from;
	bool source_visible, dirty, seen, have_bounds, capture_failed;
	int min_x, min_y, max_x, max_y;
	int corner_radius;
	struct wlr_addon private_mark;
};

struct shale_overview_collect {
	struct shale_server *server;
	struct shale_subspace *subspace;
	const char *app_id;
	int count;
	bool failed;
};

struct shale_toplevel *shale_overview_card_window(struct shale_server *server,
						  const struct shale_overview_card *card);
void shale_overview_card_free(struct shale_server *server, struct shale_overview_card *card);
void shale_overview_dispatch_action(struct shale_server *server, const char *tmpl,
				    uint32_t node_id);
void shale_overview_destroy(struct shale_server *server);
bool shale_overview_card_refresh(struct shale_server *server, struct shale_overview_card *card,
				 struct shale_toplevel *toplevel);
bool shale_overview_card_capture(struct shale_overview_card *card, struct shale_toplevel *toplevel);
bool shale_overview_card_add(struct shale_overview_collect *ctx, struct shale_node *node);
void shale_overview_collect_leaf(struct shale_node *node, void *data);
void shale_overview_card_apply_box(struct shale_server *server, struct shale_overview_card *card,
				   struct wlr_box box, double opacity);
void shale_overview_select_card(struct shale_server *server, struct shale_overview_card *selected);
void shale_overview_select_next(struct shale_server *server, int direction);
bool shale_overview_reconcile_cards(struct shale_server *server);

#endif
