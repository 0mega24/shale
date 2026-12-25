// SPDX-License-Identifier: BSD-2-Clause
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/xwayland.h>

#include "shale.h"

struct wlr_surface *shale_toplevel_surface(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->base->surface;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->surface;
	}
	return NULL;
}

const char *shale_toplevel_app_id(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->app_id;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->class;
	}
	return NULL;
}

const char *shale_toplevel_instance(struct shale_toplevel *toplevel) {
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->instance;
	}
	return "";
}

const char *shale_toplevel_title(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->title;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->title;
	}
	return NULL;
}

void shale_toplevel_set_size(struct shale_toplevel *toplevel, int width, int height) {
	if (width < 1) {
		width = 1;
	}
	if (height < 1) {
		height = 1;
	}
	if (toplevel->xdg_toplevel != NULL) {
		struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
		const struct wlr_box *now = &xdg->base->geometry;
		/* The map comes before its commit is noted as an answer: there it is one when it
		 * has the size. */
		const struct shale_isize wanted = {width, height};
		bool noted = toplevel->answer.serial == xdg->base->current.configure_serial;
		const struct shale_isize *answer = noted ? &toplevel->answer.size : &wanted;
		/* wlroots sends each call to the client, and many clients answer with a frame. A
		 * client can answer with another size, as a terminal with its cells; only one that
		 * left its answer by itself is asked again. */
		if (xdg->scheduled.width != width || xdg->scheduled.height != height ||
		    now->width != answer->width || now->height != answer->height) {
			wlr_xdg_toplevel_set_size(xdg, width, height);
		}
	} else if (toplevel->xwayland_surface != NULL) {
		int bw = shale_toplevel_border_width(toplevel);
		int x = shale_toplevel_subspace(toplevel) ? toplevel->box.x + bw
							  : toplevel->scene_tree->node.x;
		int y = shale_toplevel_subspace(toplevel) ? toplevel->box.y + bw
							  : toplevel->scene_tree->node.y;
		shale_xwayland_configure(toplevel, x, y, width, height);
	}
}

void shale_toplevel_set_activated(struct shale_toplevel *toplevel, bool activated) {
	activated = activated || shale_transient_seats_focuses(toplevel->server, toplevel);
	if (toplevel->xdg_toplevel != NULL) {
		/* wlroots sends each call to the client, and many clients answer with a frame. */
		if (toplevel->xdg_toplevel->scheduled.activated != activated) {
			wlr_xdg_toplevel_set_activated(toplevel->xdg_toplevel, activated);
		}
	} else if (toplevel->xwayland_surface != NULL) {
		shale_xwayland_set_activated(toplevel, activated);
	}
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_activated(toplevel->foreign_handle, activated);
	}
	shale_events_changed_window(toplevel);
}

void shale_toplevel_set_fullscreen(struct shale_toplevel *toplevel, bool fullscreen) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_fullscreen(toplevel->xdg_toplevel, fullscreen);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_set_fullscreen(toplevel->xwayland_surface, fullscreen);
	}
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_fullscreen(toplevel->foreign_handle, fullscreen);
	}
}

static void shale_toplevel_send_close_now(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_send_close(toplevel->xdg_toplevel);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_close(toplevel->xwayland_surface);
	}
}

pid_t shale_toplevel_pid(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		pid_t pid = 0;
		struct wl_client *client =
		    wl_resource_get_client(toplevel->xdg_toplevel->base->resource);
		wl_client_get_credentials(client, &pid, NULL, NULL);
		return pid;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->pid;
	}
	return 0;
}

/* A hide shrinks the window. */
static void place_at_rest(struct shale_toplevel *toplevel) {
	bool have_box;
	struct wlr_box box = shale_toplevel_current_box(toplevel, &have_box);
	if (have_box) {
		shale_toplevel_apply_animated_box(toplevel, box);
	}
}

static void disable_toplevel_scene(struct shale_toplevel *toplevel, void *data) {
	(void)data;
	if (toplevel->scene_tree == NULL) {
		return;
	}
	place_at_rest(toplevel);
	shale_toplevel_set_enabled(toplevel, false);
	shale_effects_apply_toplevel(toplevel);
	shale_pointer_schedule_lookup(toplevel->server);
}

void shale_toplevel_come_in_view(struct shale_toplevel *toplevel) {
	if (!toplevel->scrolled_out) {
		return;
	}
	toplevel->scrolled_out = false;
	if (shale_toplevel_hiding(toplevel)) {
		toplevel->anim.on_complete = NULL; /* it turns round, or goes on from here */
	}
	if (shale_toplevel_drawn(toplevel) && !shale_toplevel_is_visible(toplevel)) {
		shale_toplevel_set_enabled(toplevel, true);
	}
}

/* On the way to its new place it is still cut at the edge of the monitor, as a column. */
void shale_toplevel_leave_row(struct shale_toplevel *toplevel) {
	toplevel->leaves_row =
	    toplevel->in_row || (toplevel->leaves_row && shale_toplevel_scale_animating(toplevel));
	toplevel->in_row = false;
	shale_toplevel_come_in_view(toplevel);
}

void shale_toplevel_leave_view(struct shale_toplevel *toplevel) {
	toplevel->scrolled_out = true;
	if (toplevel->scene_tree == NULL || !toplevel->scene_tree->node.enabled ||
	    toplevel->slide.leaves != 0) { /* the change of the workspace hides it */
		return;
	}
	if (shale_toplevel_scale_animating(toplevel)) {
		toplevel->anim.on_complete = disable_toplevel_scene;
	} else {
		disable_toplevel_scene(toplevel, NULL);
	}
	shale_events_changed_window(toplevel);
	shale_xwayland_restack(toplevel->server);
	shale_pointer_schedule_lookup(toplevel->server);
}

void shale_toplevel_go_behind(struct shale_toplevel *toplevel) {
	if (toplevel->scene_tree == NULL || !toplevel->scene_tree->node.enabled ||
	    shale_toplevel_hiding(toplevel)) {
		return;
	}
	shale_resize_cancel(toplevel); /* the others do not wait for one that nobody will see */
	if (toplevel->slide.active) {
		disable_toplevel_scene(toplevel, NULL);
	} else {
		if (!toplevel->anim.active) {
			toplevel->anim = (struct shale_animation_state){.active = true};
		}
		toplevel->anim.on_complete = disable_toplevel_scene;
		shale_animation_schedule(toplevel->server);
	}
	shale_events_changed_window(toplevel);
	shale_xwayland_restack(toplevel->server);
	shale_pointer_schedule_lookup(toplevel->server);
}

/* True while the fade of shale_toplevel_set_visible(toplevel, false) runs. */
bool shale_toplevel_hiding(struct shale_toplevel *toplevel) {
	return toplevel->anim.active && toplevel->anim.on_complete == disable_toplevel_scene;
}

bool shale_toplevel_is_visible(const struct shale_toplevel *toplevel) {
	/* The scene stays as it was while no monitor is there. */
	return toplevel->server->model.now.focus_monitor != 0 && toplevel->scene_tree != NULL &&
	       toplevel->scene_tree->node.enabled && !toplevel->slide.comes_in;
}

void shale_toplevel_set_enabled(struct shale_toplevel *toplevel, bool enabled) {
	toplevel->slide.leaves = 0;
	if (toplevel->slide.active) { /* the next frame of a swipe takes it again */
		toplevel->slide.active = toplevel->slide.comes_in = false;
		shale_toplevel_set_slide(toplevel, 0, 0);
	}
	if (!enabled && toplevel->resize.waits) {
		shale_resize_cancel(toplevel); /* its client goes on */
		shale_toplevel_end_scale(toplevel);
		place_at_rest(toplevel);
	}
	bool entering = enabled && !toplevel->scene_tree->node.enabled;
	if (enabled && shale_toplevel_hiding(toplevel)) {
		toplevel->anim.on_complete = NULL; /* it would disable the window */
		shale_toplevel_finish_animation(toplevel);
		place_at_rest(toplevel);
		entering = true;
	}
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, enabled);
	shale_tab_row_follow(toplevel);
	shale_events_changed_window(toplevel);
	if (entering) {
		/* Undo the partial fade of a hide: the scene skips a disabled window. */
		shale_effects_apply_toplevel(toplevel);
		shale_pointer_schedule_lookup(
		    toplevel->server); /* it can be below a pointer that rests */
	}
	shale_xwayland_restack(toplevel->server);
}

/* Only a change of state animates: a visible window does not restart its show animation,
 * and a hidden or hiding one does not restart its fade. Borders stay with the border rule. */
void shale_toplevel_set_visible(struct shale_toplevel *toplevel, bool visible) {
	if (toplevel->scene_tree == NULL) {
		return;
	}
	bool hiding = shale_toplevel_hiding(toplevel);
	bool entering = !toplevel->scene_tree->node.enabled || hiding;
	bool slides = toplevel->server->workspace_change.changes == SHALE_WORKSPACE_SLIDE;
	if (visible) {
		if (entering && !slides) { /* first: it goes on from where a hide is */
			shale_toplevel_start_show_animation(toplevel);
		}
		toplevel->slide.comes_in &= !slides;
		shale_toplevel_set_enabled(toplevel, true);
		shale_effects_apply_toplevel(toplevel);
		if (hiding) { /* it takes input again */
			shale_pointer_schedule_lookup(toplevel->server);
		}
		return;
	}
	if (entering) {
		return;
	}
	if (slides) {
		toplevel->slide.comes_in = true; /* it leaves in the picture */
	} else if (toplevel->slide.active) {
		disable_toplevel_scene(toplevel, NULL); /* the fingers moved it out */
	} else {
		shale_toplevel_start_hide_animation(toplevel, disable_toplevel_scene, NULL);
	}
	shale_events_changed_window(toplevel); /* it leaves the stack of its monitor */
	shale_xwayland_restack(toplevel->server);
	shale_pointer_schedule_lookup(toplevel->server);
}

/* Send close immediately; retained animation begins when unmap occurs. The locked flag stops each
 * request to close, from a command and from a taskbar. A kill passes. */
bool shale_toplevel_close(struct shale_toplevel *toplevel) {
	if (toplevel->flags & SHALE_WINDOW_FLAG_PROTECTED) {
		shale_log_info("window %u is protected and stays open", toplevel->id);
		return false;
	}
	/* A close request may open a save dialog or be cancelled. Keep the
	 * live window visible and managed; unmap owns the closing snapshot. */
	shale_toplevel_send_close_now(toplevel);
	return true;
}

/* The window goes as with each other client that ends. A Wayland client also loses its connection:
 * its process can be gone, or out of reach in a container. */
bool shale_toplevel_kill(struct shale_toplevel *toplevel) {
	pid_t pid = shale_toplevel_pid(toplevel);
	/* kill() takes 0 for the process group of shale. */
	bool reached = pid > 1 && pid != getpid() && kill(pid, SIGKILL) == 0;
	if (toplevel->xdg_toplevel != NULL) {
		wl_client_destroy(wl_resource_get_client(toplevel->xdg_toplevel->base->resource));
		return true;
	}
	return reached;
}

bool shale_toplevel_update(struct shale_toplevel *top) {
	bool changed = shale_toplevel_update_window_state(top);
	return shale_foreign_toplevel_update(top) || changed;
}
