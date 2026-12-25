// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <wlr/types/wlr_server_decoration.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_toplevel_icon_v1.h>

#include "shale.h"

static void toplevel_map(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, map);
	(void)data;
	shale_toplevel_map(toplevel);
	/* The first configure can have promised it. */
	shale_toplevel_set_activated(toplevel, toplevel == toplevel->server->focused_toplevel);
}

static void xdg_toplevel_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, unmap);
	shale_toplevel_unmap(toplevel);
}

/* The size that the client gave its window, else the size of its surface. */
static bool toplevel_content_size(struct shale_toplevel *toplevel, struct shale_isize *size) {
	if (shale_toplevel_geometry_size(toplevel, size)) {
		return true;
	}
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	if (surface == NULL || surface->current.width <= 0 || surface->current.height <= 0) {
		return false;
	}
	*size = (struct shale_isize){surface->current.width, surface->current.height};
	return true;
}

/* The box of its picture. A resize of the user moves it at once, and so does the answer to it. */
static void fit_box(struct shale_toplevel *toplevel, struct wlr_box given) {
	const struct wlr_box drawn = shale_placement_drawn_box(toplevel, given);
	if (wlr_box_equal(&drawn, &toplevel->box)) {
		return;
	}
	if (toplevel->anim.active) {
		shale_toplevel_apply_outer_box(toplevel, given);
	} else {
		shale_toplevel_apply_outer_box_immediate(toplevel, given);
	}
	shale_border_update(toplevel, shale_toplevel_is_focused(toplevel->server, toplevel));
}

static void resync_floating_box_to_surface_size(struct shale_toplevel *toplevel, bool answers) {
	struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	/* An answer to an old size is no wish of the client: the next one is on its way. */
	if (xdg->scheduled.width != xdg->current.width ||
	    xdg->scheduled.height != xdg->current.height) {
		if (toplevel->rounded.cells) {
			fit_box(toplevel, toplevel->given);
		}
		return;
	}
	struct shale_isize current;
	if (!toplevel_content_size(toplevel, &current)) {
		return;
	}
	bool changed = current.width != toplevel->last_synced_content_w ||
		       current.height != toplevel->last_synced_content_h;
	toplevel->last_synced_content_w = current.width;
	toplevel->last_synced_content_h = current.height;
	const struct shale_isize asked = toplevel->answer.asked;
	answers = answers && asked.width > 0 && asked.height > 0; /* else it chose */
	if (!changed && !answers) {
		return;
	}
	if (answers) {
		shale_placement_learn_drawn(toplevel, current);
		const struct wlr_box given =
		    shale_floating_keep_reachable(toplevel, toplevel->given);
		if (!wlr_box_equal(&given, &toplevel->given)) {
			shale_placement_set_box(toplevel, given);
		}
		fit_box(toplevel, given);
		return;
	}
	int bw = shale_toplevel_border_width(toplevel);
	struct shale_isize want = {current.width + bw * 2, current.height + bw * 2};
	if (want.width == toplevel->box.width && want.height == toplevel->box.height) {
		return;
	}
	struct wlr_box box = shale_placement_resize(toplevel, toplevel->box, want);
	if (wlr_box_equal(&box, &toplevel->box)) {
		/* Ask once; a client that cannot be so small answers with the same size. */
		wlr_xdg_toplevel_set_size(xdg, box.width - bw * 2, box.height - bw * 2);
		return;
	}
	toplevel->rounded.asked = toplevel->rounded.got = (struct shale_isize){0};
	box = shale_floating_keep_reachable(toplevel, box);
	shale_placement_take_size(toplevel, box);
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, shale_toplevel_is_focused(toplevel->server, toplevel));
}

static void xdg_toplevel_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, commit);
	if (shale_toplevel_subspace(toplevel) != 0) {
		shale_overview_mark_dirty(toplevel->server, toplevel->id);
	}

	struct wlr_xdg_surface *xdg = toplevel->xdg_toplevel->base;
	const struct shale_isize drawn = {xdg->geometry.width, xdg->geometry.height};
	const struct shale_answer before = toplevel->answer;
	/* A new focus asks for no size: one that comes with it is the client's own. */
	const struct shale_isize asked = {toplevel->xdg_toplevel->current.width,
					  toplevel->xdg_toplevel->current.height};
	bool answers =
	    asked.width != before.asked.width || asked.height != before.asked.height ||
	    /* Some clients answer with their old picture, and draw the new size after that. */
	    ((drawn.width != before.size.width || drawn.height != before.size.height) &&
	     abs(drawn.width - asked.width) <= abs(before.size.width - asked.width) &&
	     abs(drawn.height - asked.height) <= abs(before.size.height - asked.height));
	if (answers || before.serial != xdg->current.configure_serial) {
		toplevel->answer = (struct shale_answer){
		    .serial = xdg->current.configure_serial, .size = drawn, .asked = asked};
	}
	if (xdg->initial_commit) {
		wlr_xdg_toplevel_set_wm_capabilities(
		    toplevel->xdg_toplevel, WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE |
						WLR_XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN |
						WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE);
		shale_toplevel_configure_first(toplevel);
	} else if (shale_toplevel_is_floating(toplevel) && !toplevel->maximized) {
		resync_floating_box_to_surface_size(toplevel,
						    answers); /* before content_committed */
	} else if (shale_placement_is_scratch(toplevel) &&
		   toplevel->xdg_toplevel->scheduled.width == asked.width &&
		   toplevel->xdg_toplevel->scheduled.height == asked.height &&
		   drawn.width <= asked.width && drawn.height <= asked.height) {
		shale_scratchpad_take_answer(toplevel, drawn);
	}
}

static void xdg_toplevel_set_title(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, set_title);
	shale_private_update(toplevel->server);
	shale_events_mark_window(toplevel);
	shale_overview_handle_title(toplevel->server);
	shale_foreign_toplevel_update(toplevel);
}

static void xdg_toplevel_set_app_id(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, set_app_id);
	shale_private_update(toplevel->server);
	shale_events_mark_window(toplevel);
	shale_overview_handle_title(toplevel->server);
	shale_foreign_toplevel_update(toplevel);
}

static void xdg_toplevel_set_parent(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, set_parent);
	/* GTK gives a parent of another process some time after the first frame. A window that is
	 * still as it opened, with no press or key since then, is placed as at its map. */
	struct shale_server *server = top->server;
	if (top->xdg_toplevel->parent == NULL) {
		top->parent.lost = server->user_actions;
	} else {
		const struct wlr_scene_tree *tree = top->xdg_toplevel->parent->base->data;
		const struct shale_toplevel *parent = tree != NULL ? tree->node.data : NULL;
		top->parent.id = parent != NULL ? parent->id : 0;
	}
	shale_placement_tell_parent(top);
	if (top->xdg_toplevel->parent != NULL && shale_toplevel_is_tiled(top) &&
	    !wlr_box_empty(&top->opened.box) && wlr_box_equal(&top->box, &top->opened.tile) &&
	    (server->user_actions == 0 ||
	     (int32_t)(server->last_user_action_msec - top->opened.msec) <= 0)) {
		shale_id d = shale_toplevel_place(top);
		struct wlr_box box =
		    fit_box_to_bounds(top->opened.box, shale_subspace_layout_rect(server, d));
		shale_tree_float_toplevel(server, top);
		shale_floating_set_box(top, box);
		shale_toplevel_ask_dialog_size(top);
		shale_border_update(top, shale_toplevel_is_focused(server, top));
	}
	shale_foreign_toplevel_update(top);
}

static void xdg_toplevel_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, destroy);
	shale_toplevel_unmanage(toplevel);
	/* The xdg_surface, and what a client made for it, can outlive the window. */
	toplevel->xdg_toplevel->base->data = NULL;
	wlr_xdg_toplevel_icon_v1_unref(toplevel->icon);
	toplevel->icon = NULL;

	wl_list_remove(&toplevel->capture_link);
	shale_toplevel_scene_destroy(toplevel);
	shale_toplevel_capture_destroy(toplevel);

	wl_list_remove(&toplevel->map.link);
	wl_list_remove(&toplevel->unmap.link);
	wl_list_remove(&toplevel->commit.link);
	wl_list_remove(&toplevel->destroy.link);
	wl_list_remove(&toplevel->set_title.link);
	wl_list_remove(&toplevel->set_app_id.link);
	wl_list_remove(&toplevel->set_parent.link);
	wl_list_remove(&toplevel->request_move.link);
	wl_list_remove(&toplevel->request_resize.link);
	wl_list_remove(&toplevel->request_maximize.link);
	wl_list_remove(&toplevel->request_minimize.link);
	wl_list_remove(&toplevel->request_fullscreen.link);

	shale_events_forget_window(toplevel);
	free(toplevel);
}

static void xdg_toplevel_request_move(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_move);
	struct wlr_xdg_toplevel_move_event *event = data;
	shale_client_interactive(SHALE_CURSOR_MOVE, toplevel, 0, event->seat, event->serial);
}

static void xdg_toplevel_request_resize(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_resize);
	struct wlr_xdg_toplevel_resize_event *event = data;
	shale_client_interactive(SHALE_CURSOR_RESIZE, toplevel, event->edges, event->seat,
				 event->serial);
}

static void xdg_toplevel_request_maximize(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, request_maximize);
	shale_toplevel_request_maximized(top, top->xdg_toplevel->requested.maximized);
	if (top->xdg_toplevel->base->initialized) {
		wlr_xdg_surface_schedule_configure(top->xdg_toplevel->base);
	}
}
static void xdg_toplevel_request_minimize(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, request_minimize);
	shale_toplevel_set_minimized(top, true);
}

static void xdg_toplevel_request_fullscreen(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_fullscreen);
	/* A client does not know where its window is, so the output it names is a guess. It counts
	 * only before the map. */
	shale_toplevel_request_fullscreen(toplevel, toplevel->xdg_toplevel->requested.fullscreen,
					  NULL);
	if (toplevel->xdg_toplevel->base->initialized) {
		wlr_xdg_surface_schedule_configure(toplevel->xdg_toplevel->base);
	}
}

static void server_new_xdg_toplevel(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_xdg_toplevel);
	struct wlr_xdg_toplevel *xdg_toplevel = data;

	struct shale_toplevel *toplevel = shale_xcalloc(1, sizeof(*toplevel));
	toplevel->server = server;
	toplevel->xdg_toplevel = xdg_toplevel;
	toplevel->scene_tree =
	    wlr_scene_tree_create(shale_fx_layer(toplevel->server, SHALE_FX_TILED_NORMAL));
	if (toplevel->scene_tree == NULL || !shale_fx_blur_toplevel_create(toplevel)) {
		if (toplevel->scene_tree != NULL) {
			wlr_scene_node_destroy(&toplevel->scene_tree->node);
		}
		free(toplevel);
		return;
	}
	/* The restack brings it up to its place, and the windows above that stay. */
	wlr_scene_node_lower_to_bottom(&toplevel->scene_tree->node);
	/* Capture snapshots on unmap before scene helper teardown. */
	toplevel->unmap.notify = xdg_toplevel_unmap;
	wl_signal_add(&xdg_toplevel->base->surface->events.unmap, &toplevel->unmap);
	toplevel->content_tree =
	    wlr_scene_xdg_surface_create(toplevel->scene_tree, xdg_toplevel->base);
	if (toplevel->content_tree == NULL) {
		wl_list_remove(&toplevel->unmap.link);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		free(toplevel);
		return;
	}
	if (!shale_toplevel_capture_create(toplevel)) {
		wl_list_remove(&toplevel->unmap.link);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		free(toplevel);
		return;
	}
	wl_list_insert(&server->capture_toplevels, &toplevel->capture_link);
	toplevel->scene_tree->node.data = toplevel;
	toplevel->content_tree->node.data = toplevel;
	xdg_toplevel->base->data = toplevel->content_tree;

	toplevel->map.notify = toplevel_map;
	wl_signal_add(&xdg_toplevel->base->surface->events.map, &toplevel->map);
	toplevel->commit.notify = xdg_toplevel_commit;
	wl_signal_add(&xdg_toplevel->base->surface->events.commit, &toplevel->commit);

	toplevel->destroy.notify = xdg_toplevel_destroy;
	wl_signal_add(&xdg_toplevel->events.destroy, &toplevel->destroy);
	toplevel->set_title.notify = xdg_toplevel_set_title;
	wl_signal_add(&xdg_toplevel->events.set_title, &toplevel->set_title);
	toplevel->set_parent.notify = xdg_toplevel_set_parent;
	wl_signal_add(&xdg_toplevel->events.set_parent, &toplevel->set_parent);
	toplevel->set_app_id.notify = xdg_toplevel_set_app_id;
	wl_signal_add(&xdg_toplevel->events.set_app_id, &toplevel->set_app_id);

	toplevel->request_move.notify = xdg_toplevel_request_move;
	wl_signal_add(&xdg_toplevel->events.request_move, &toplevel->request_move);
	toplevel->request_resize.notify = xdg_toplevel_request_resize;
	wl_signal_add(&xdg_toplevel->events.request_resize, &toplevel->request_resize);
	toplevel->request_maximize.notify = xdg_toplevel_request_maximize;
	wl_signal_add(&xdg_toplevel->events.request_maximize, &toplevel->request_maximize);
	toplevel->request_minimize.notify = xdg_toplevel_request_minimize;
	wl_signal_add(&xdg_toplevel->events.request_minimize, &toplevel->request_minimize);
	wlr_xdg_surface_ping(xdg_toplevel->base);
	toplevel->request_fullscreen.notify = xdg_toplevel_request_fullscreen;
	wl_signal_add(&xdg_toplevel->events.request_fullscreen, &toplevel->request_fullscreen);
}

struct shale_decoration {
	struct wlr_xdg_toplevel_decoration_v1 *deco;
	struct wl_listener request_mode;
	struct wl_listener destroy;
};

static void decoration_request_mode(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_decoration *decoration = wl_container_of(listener, decoration, request_mode);
	if (decoration->deco->toplevel->base->initialized) {
		wlr_xdg_toplevel_decoration_v1_set_mode(
		    decoration->deco, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
	}
}

static void decoration_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_decoration *decoration = wl_container_of(listener, decoration, destroy);
	wl_list_remove(&decoration->request_mode.link);
	wl_list_remove(&decoration->destroy.link);
	free(decoration);
}

static void server_new_toplevel_decoration(struct wl_listener *listener, void *data) {
	(void)listener;
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;
	/* The first configure sends it, also when the client asks for no mode. */
	deco->scheduled_mode = WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;

	struct shale_decoration *decoration = shale_xcalloc(1, sizeof(*decoration));
	decoration->deco = deco;

	decoration->request_mode.notify = decoration_request_mode;
	wl_signal_add(&deco->events.request_mode, &decoration->request_mode);
	decoration->destroy.notify = decoration_destroy;
	wl_signal_add(&deco->events.destroy, &decoration->destroy);
}

struct activation_evidence {
	struct wl_listener destroy;
	bool allowed;
};
static void activation_token_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct activation_evidence *evidence = wl_container_of(listener, evidence, destroy);
	wl_list_remove(&evidence->destroy.link);
	free(evidence);
}
static void activation_new_token(struct wl_listener *listener, void *data) {
	struct shale_server *s = wl_container_of(listener, s, xdg_activation_new_token);
	struct wlr_xdg_activation_token_v1 *token = data;
	struct activation_evidence *evidence = shale_xcalloc(1, sizeof(*evidence));
	bool recent =
	    s->user_actions > 0 && (uint32_t)(shale_now_msec() - s->last_user_action_msec) <= 5000;
	if (!shale_input_is_modal(s) && recent && token->seat == s->seat &&
	    s->cursor_mode == SHALE_CURSOR_PASSTHROUGH) {
		struct wlr_seat_client *keyboard = s->seat->keyboard_state.focused_client;
		struct wlr_seat_client *pointer = s->seat->pointer_state.focused_client;
		evidence->allowed =
		    (keyboard && wlr_seat_client_validate_event_serial(keyboard, token->serial)) ||
		    (pointer && wlr_seat_client_validate_event_serial(pointer, token->serial));
	}
	token->data = evidence;
	evidence->destroy.notify = activation_token_destroyed;
	wl_signal_add(&token->events.destroy, &evidence->destroy);
}
static void xdg_activation_request_activate(struct wl_listener *listener, void *data) {
	struct shale_server *s = wl_container_of(listener, s, xdg_activation_request_activate);
	struct wlr_xdg_activation_v1_request_activate_event *event = data;
	struct wlr_xdg_toplevel *xdg = wlr_xdg_toplevel_try_from_wlr_surface(event->surface);
	if (!xdg || !xdg->base->data) {
		return;
	}
	struct wlr_scene_tree *tree = xdg->base->data;
	struct shale_toplevel *top = tree->node.data;
	if (!top) {
		return;
	}
	if (!event->surface->mapped &&
	    shale_scratchpad_take_token(top, wlr_xdg_activation_token_v1_get_name(event->token))) {
		return; /* the map shows it */
	}
	/* Tokens created through the compositor-side API have no client
	 * evidence. Client tokens always pass through activation_new_token
	 * above. */
	struct activation_evidence *evidence = event->token->data;
	bool allowed = !shale_input_is_modal(s) && s->cursor_mode == SHALE_CURSOR_PASSTHROUGH &&
		       (!evidence || evidence->allowed);
	if (!event->surface->mapped || !shale_toplevel_subspace(top)) {
		top->activation_pending = allowed;
		top->activation_urgent = !allowed;
	} else {
		shale_toplevel_apply_activation(top, shale_toplevel_find_activation(top, allowed),
						"xdg-activation");
	}
}

void shale_surface_init(struct shale_server *server) {
	wl_list_init(&server->popups);
	/* Advertise the legacy server-decoration protocol for GTK clients that
	 * use it instead of xdg-decoration. */
	server->server_decoration_manager =
	    wlr_server_decoration_manager_create(server->wl_display);
	if (server->server_decoration_manager != NULL) {
		/* Only the default: GTK 3 asks again after each answer that is not its wish. */
		wlr_server_decoration_manager_set_default_mode(
		    server->server_decoration_manager, WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);
	}

	server->xdg_shell = wlr_xdg_shell_create(server->wl_display, 6);
	server->new_xdg_toplevel.notify = server_new_xdg_toplevel;
	wl_signal_add(&server->xdg_shell->events.new_toplevel, &server->new_xdg_toplevel);
	server->new_xdg_popup.notify = shale_popup_handle_new;
	wl_signal_add(&server->xdg_shell->events.new_popup, &server->new_xdg_popup);

	server->xdg_decoration_manager = wlr_xdg_decoration_manager_v1_create(server->wl_display);
	server->new_toplevel_decoration.notify = server_new_toplevel_decoration;
	wl_signal_add(&server->xdg_decoration_manager->events.new_toplevel_decoration,
		      &server->new_toplevel_decoration);

	server->xdg_activation = wlr_xdg_activation_v1_create(server->wl_display);
	server->xdg_activation->token_timeout_msec = 5000;
	server->xdg_activation_new_token.notify = activation_new_token;
	wl_signal_add(&server->xdg_activation->events.new_token, &server->xdg_activation_new_token);
	server->xdg_activation_request_activate.notify = xdg_activation_request_activate;
	wl_signal_add(&server->xdg_activation->events.request_activate,
		      &server->xdg_activation_request_activate);
}

void shale_surface_finish(struct shale_server *server) {
	wl_list_remove(&server->new_xdg_toplevel.link);
	wl_list_remove(&server->new_xdg_popup.link);
	wl_list_remove(&server->new_toplevel_decoration.link);
	wl_list_remove(&server->xdg_activation_request_activate.link);
	wl_list_remove(&server->xdg_activation_new_token.link);
}
