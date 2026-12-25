// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_OVERVIEW_CARDS_H
#define SHALE_OVERVIEW_CARDS_H

#include "shale.h"

struct shale_overview_card {
	struct wl_list link;
	uint32_t subspace_id;
	uint32_t monitor_id; /* with the card: in the switcher not that of the window */
	uint32_t window_id;  /* its content and its private mark are of this one; 0: none yet */
	struct wlr_scene_tree *tree, *preview;
	struct wlr_scene_rect *highlight, *border, *dim;
	struct fx_shadow *shadow;
	struct fx_blur *blur;
	struct wlr_scene_buffer *icon;
	struct wl_list buffers;
	struct wlr_box source, target, current, transition_from;
	struct wlr_box rest; /* of the window at rest; source has what it has drawn */
	struct wlr_box away; /* where it comes from, and goes to at the close */
	struct wlr_box placed, placed_visible;		  /* what its buffers have */
	const struct shale_overview_thumbnail *thumbnail; /* NULL: the cards are in rows */
	bool minimized;					  /* its workspace does not show it */
	bool found;					  /* by the search */
	bool source_visible, dirty, seen, have_bounds, capture_failed;
	int min_x, min_y, max_x, max_y;
	int corner_radius;
	const struct wlr_scene_buffer *drawn; /* of the window: this one has new content */
	pixman_region32_t damage;	      /* of it, in pixels of the buffer */
	bool all_drawn;			      /* others too */
	struct shale_private_mark private_mark;
};

/* A small copy of a monitor that shows one workspace; the cards are on it. */
struct shale_overview_thumbnail {
	struct wl_list link;
	uint32_t subspace_id, monitor_id; /* subspace 0: the backdrop of the monitor */
	struct wlr_scene_tree *tree;
	struct wlr_scene_rect *ground; /* where there is no wallpaper */
	struct wlr_box monitor, target, current, transition_from, away;
	struct wlr_box label;  /* the room for the name of the workspace */
	struct wlr_box limits; /* nothing of it is drawn past these */
	struct wlr_box placed, placed_limits;
	struct wl_list pictures; /* the wallpaper */
	bool shown;		 /* the monitor shows this workspace */
	bool centered;		 /* the one in the middle, when not all fit */
	bool touches;		 /* another monitor */
	bool fresh, seen;
};

struct shale_overview_collect {
	struct shale_server *server;
	shale_id subspace;
	const char *app_id;
	bool keep_all; /* also what the search does not find */
	bool failed;
};

struct shale_toplevel *shale_overview_card_window(struct shale_server *server,
						  const struct shale_overview_card *card);
void shale_overview_card_free(struct shale_server *server, struct shale_overview_card *card);
/* `shalec SUBJECT ID FLAG [TO]`, without TO when it is 0. */
void shale_overview_run(struct shale_server *server, const char *subject, shale_id id,
			const char *flag, shale_id to);
void shale_overview_destroy(struct shale_server *server);
/* New places for all cards and thumbnails. */
bool shale_overview_arrange(struct shale_server *server, bool animate);
/* Ends the Overview: the "node" or "subspace" with the id gets the focus, and then all flies to
 * where it is after that. NULL: the focus stays. */
void shale_overview_leave(struct shale_server *server, const char *subject, shale_id id,
			  bool by_pointer);
bool shale_overview_uses_monitor(const struct shale_server *server, shale_id monitor);
bool shale_overview_card_update(struct shale_server *server, struct shale_overview_card *card,
				struct shale_toplevel *toplevel);
bool shale_overview_card_capture(struct shale_overview_card *card, struct shale_toplevel *toplevel);
void shale_overview_card_add(struct shale_overview_collect *ctx, struct shale_toplevel *toplevel);
void shale_overview_card_apply_box(struct shale_server *server, struct shale_overview_card *card,
				   struct wlr_box box, double opacity);
void shale_overview_select_card(struct shale_server *server, struct shale_overview_card *selected);
/* Also brings its workspace to the middle. */
void shale_overview_show_card(struct shale_server *server, struct shale_overview_card *card);
void shale_overview_select_next(struct shale_server *server, int direction);
bool shale_overview_update_cards(struct shale_server *server);

/* overview_thumbnails.c */
bool shale_overview_wants_thumbnails(const struct shale_server *server);
struct wlr_box shale_overview_window_box(struct shale_server *server,
					 const struct shale_overview_card *card);
/* A thumbnail for each workspace that has one, after the cards are known. */
bool shale_overview_thumbnails_update(struct shale_server *server);
void shale_overview_thumbnails_arrange(struct shale_server *server);
void shale_overview_thumbnails_place(struct shale_server *server, double progress);
void shale_overview_thumbnails_free(struct shale_server *server);
struct shale_overview_thumbnail *shale_overview_thumbnail_at(struct shale_server *server, double x,
							     double y);
/* Brings the workspace to the middle. False: it is there, or there are no thumbnails. */
bool shale_overview_center(struct shale_server *server, uint32_t subspace_id);
/* The next one on this monitor, or the one before. */
bool shale_overview_step(struct shale_server *server, shale_id monitor, int direction);

int shale_overview_selection_width(struct shale_server *server);
/* The corners of the box that are not cut off at the limits have this radius. */
struct fx_corner_radii shale_overview_corners(struct wlr_box box, struct wlr_box limits,
					      int radius);

#endif
