// SPDX-License-Identifier: BSD-2-Clause
/* The EGL context of the renderer stays current. The renderer gives back the context that was
 * current before each upload. If there was none, NVIDIA finishes the whole copy before it lets go:
 * 0.6 ms for each frame of a shm window. But it also frees the memory of its copies only then, so
 * shale gives the context back once GIVE_BACK bytes were uploaded. docs/performance.md has the
 * numbers.
 *
 * A reset of the GPU takes the context away with all textures. shale then makes a new renderer, and
 * loads the last buffer of each surface again. */
#include "shale.h"

#include <GLES3/gl3.h>
#include <inttypes.h>
#include <string.h>
#include <wlr/render/egl.h>
#include <wlr/render/gles2.h>
#include <wlr/render/swapchain.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_single_pixel_buffer_v1.h>
#include <wlr/xwayland.h>

#define GIVE_BACK (16 << 20)
#define RECOVERY_MS 1000 /* between two tries */
#define SHADER_MS 20	 /* between two shaders: a frame fits */
#define ASK_MS 100	 /* so long a client has another size */

struct uploading_surface {
	struct shale_server *server;
	struct wlr_surface *surface;
	struct wl_list link; /* shale_uploads.surfaces */
	struct wl_listener client_commit, commit, destroy;
	bool ignores_alpha; /* a texture of it did once */

	/* The last one that the client gave: wlroots only knows the one that made the texture. It
	 * is not locked, so the client gets it back as always, and can draw in it or destroy it. */
	struct wlr_buffer *last;

	struct wl_listener last_destroy;
	int asked_height; /* the right one, while shale asks it to draw */
	bool one_pixel;	  /* the scene knows its color, and needs no texture */
};

static void give_back(void *data) {
	struct shale_server *server = data;
	server->uploads.idle = NULL;
	server->uploads.bytes = 0;
	server->perf.context_returns++;
	EGLDisplay display = eglGetCurrentDisplay();
	EGLContext context = eglGetCurrentContext();
	if (context != EGL_NO_CONTEXT) {
		eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
	}
}

/* A client can say that all of its surface is opaque and leave alpha below 1 in the pixels, as
 * Minecraft does. The scene then draws nothing below it, but blends a window with round corners, so
 * it would blend with the last frame. Such a texture reads alpha as 1. The client uses its buffers
 * again, so each commit says it for its own. */
static void surface_alpha_update(struct uploading_surface *entry, struct wlr_surface *surface) {
	struct wlr_texture *texture = wlr_surface_get_texture(surface);
	pixman_box32_t all = {.x2 = surface->current.width, .y2 = surface->current.height};
	bool opaque =
	    pixman_region32_contains_rectangle(&surface->opaque_region, &all) == PIXMAN_REGION_IN;
	/* shortcut: without a context it waits for the next commit, a list of the surfaces for
	 * shale_context_keep if a still window ever shows it. */
	if (texture == NULL || !wlr_texture_is_gles2(texture) ||
	    (!opaque && !entry->ignores_alpha) || eglGetCurrentContext() == EGL_NO_CONTEXT) {
		return;
	}
	struct wlr_gles2_texture_attribs attribs;
	wlr_gles2_texture_get_attribs(texture, &attribs);
	const char *version = (const char *)glGetString(GL_VERSION);
	if (!attribs.has_alpha || version == NULL || strncmp(version, "OpenGL ES 2", 11) == 0) {
		return;
	}
	if (!entry->ignores_alpha) {
		struct wlr_dmabuf_attributes dmabuf = {0};
		bool gpu = wlr_buffer_get_dmabuf(&surface->buffer->base, &dmabuf);
		shale_log_debug("alpha reads as 1: texture %s, %s, modifier 0x%" PRIx64,
				attribs.target == GL_TEXTURE_2D ? "2D" : "EXTERNAL_OES",
				gpu ? "dmabuf" : "shared memory", dmabuf.modifier);
	}
	entry->ignores_alpha = true;
	glBindTexture(attribs.target, attribs.tex);
	glTexParameteri(attribs.target, GL_TEXTURE_SWIZZLE_A, opaque ? GL_ONE : GL_ALPHA);
	glBindTexture(attribs.target, 0);
}

static void set_last(struct uploading_surface *entry, struct wlr_buffer *buffer) {
	wl_list_remove(&entry->last_destroy.link);
	wl_list_init(&entry->last_destroy.link);
	entry->last = buffer;
	if (buffer != NULL) {
		wl_signal_add(&buffer->events.destroy, &entry->last_destroy);
	}
}

static void last_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct uploading_surface *entry = wl_container_of(listener, entry, last_destroy);
	set_last(entry, NULL);
}

static void surface_client_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct uploading_surface *entry = wl_container_of(listener, entry, client_commit);
	if (entry->surface->pending.committed & WLR_SURFACE_STATE_BUFFER) {
		struct wlr_buffer *buffer = entry->surface->pending.buffer;
		set_last(entry, buffer);
		entry->one_pixel =
		    buffer != NULL && wlr_single_pixel_buffer_v1_try_from_buffer(buffer) != NULL;
	}
}

static void surface_commit(struct wl_listener *listener, void *data) {
	struct uploading_surface *entry = wl_container_of(listener, entry, commit);
	struct wlr_surface *surface = data;
	struct shale_uploads *uploads = &entry->server->uploads;
	struct wlr_shm_attributes shm;
	surface_alpha_update(entry, surface);
	shale_private_surface_committed(entry->server);
	if (!(surface->current.committed & WLR_SURFACE_STATE_BUFFER) || surface->buffer == NULL) {
		return;
	}
	/* wlroots lets go of a buffer that it copied into the texture it has. A new texture takes
	 * all of a shm buffer, and nothing of a buffer of the GPU. */
	pixman_box32_t box = *pixman_region32_extents(&surface->buffer_damage);
	if (surface->current.buffer != NULL) {
		if (!wlr_buffer_get_shm(surface->current.buffer, &shm)) {
			return;
		}
		box = (pixman_box32_t){.x2 = shm.width, .y2 = shm.height};
	}
	uploads->bytes += (size_t)(box.x2 - box.x1) * (size_t)(box.y2 - box.y1) * 4;
	if (uploads->bytes >= GIVE_BACK && uploads->idle == NULL) {
		uploads->idle = wl_event_loop_add_idle(
		    wl_display_get_event_loop(entry->server->wl_display), give_back, entry->server);
	}
}

static void surface_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct uploading_surface *entry = wl_container_of(listener, entry, destroy);
	set_last(entry, NULL);
	wl_list_remove(&entry->link);
	wl_list_remove(&entry->client_commit.link);
	wl_list_remove(&entry->commit.link);
	wl_list_remove(&entry->destroy.link);
	free(entry);
}

static void new_surface(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, uploads.new_surface);
	struct wlr_surface *surface = data;
	struct uploading_surface *entry = shale_xcalloc(1, sizeof(*entry));
	entry->server = server;
	entry->surface = surface;
	wl_list_insert(&server->uploads.surfaces, &entry->link);
	entry->last_destroy.notify = last_destroy;
	wl_list_init(&entry->last_destroy.link);
	entry->client_commit.notify = surface_client_commit;
	wl_signal_add(&surface->events.client_commit, &entry->client_commit);
	entry->commit.notify = surface_commit;
	wl_signal_add(&surface->events.commit, &entry->commit);
	entry->destroy.notify = surface_destroy;
	wl_signal_add(&surface->events.destroy, &entry->destroy);
}

/* All at once would hold up the first answer to a client, and the first window with a blur would
 * miss frames for its shaders. */
static int make_shader(void *data) {
	struct shale_server *server = data;
	if (eglGetCurrentContext() != EGL_NO_CONTEXT && fx_draw_make_next()) {
		wl_event_source_timer_update(server->uploads.shaders, SHADER_MS);
	}
	return 0;
}

/* A GPU that comes or goes takes the context away, so each drawn frame looks. */
void shale_context_keep(struct shale_server *server) {
	struct wlr_renderer *renderer = fx_get_renderer(server->renderer);
	if (eglGetCurrentContext() != EGL_NO_CONTEXT || renderer == NULL) {
		return;
	}
	struct wlr_egl *egl = wlr_gles2_renderer_get_egl(renderer);
	eglMakeCurrent(wlr_egl_get_display(egl), EGL_NO_SURFACE, EGL_NO_SURFACE,
		       wlr_egl_get_context(egl));
	wl_event_source_timer_update(server->uploads.shaders, SHADER_MS);
}

bool shale_context_works(struct wlr_output *output) {
	if (output->swapchain == NULL) {
		return true;
	}
	struct wlr_buffer *buffer = wlr_swapchain_acquire(output->swapchain);
	struct wlr_render_pass *pass =
	    buffer != NULL ? wlr_renderer_begin_buffer_pass(output->renderer, buffer, NULL) : NULL;
	if (pass != NULL) {
		EGLDisplay display = eglGetCurrentDisplay();
		EGLContext context = eglGetCurrentContext();
		wlr_render_pass_submit(pass);
		eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
	}
	wlr_buffer_unlock(buffer);
	return buffer == NULL || pass != NULL;
}

/* --- a reset of the GPU */
/* Gives a surface its texture again. The client may be drawing its next frame in that buffer: then
 * the window shows a part of it, until that frame comes. */
static void load_again(struct uploading_surface *entry) {
	struct wlr_client_buffer *buffer = entry->surface->buffer;
	if (buffer == NULL || buffer->texture != NULL) {
		return;
	}
	/* A buffer of the GPU is not copied, so the one that made the texture is what shows. */
	struct wlr_dmabuf_attributes dmabuf;
	bool gpu = buffer->source != NULL && wlr_buffer_get_dmabuf(buffer->source, &dmabuf);
	struct wlr_buffer *source = gpu ? buffer->source : entry->last;
	if (source == NULL || source->width != buffer->base.width ||
	    source->height != buffer->base.height) {
		return;
	}
	buffer->texture = wlr_texture_from_buffer(entry->server->renderer, source);
	if (buffer->texture != NULL) {
		wl_list_remove(&buffer->WLR_PRIVATE.renderer_destroy.link);
		wl_signal_add(&buffer->texture->renderer->events.destroy,
			      &buffer->WLR_PRIVATE.renderer_destroy);
		surface_alpha_update(entry, entry->surface);
	}
}

static bool has_no_picture(const struct uploading_surface *entry) {
	const struct wlr_client_buffer *buffer = entry->surface->buffer;
	return buffer != NULL && buffer->texture == NULL && !entry->one_pixel;
}

/* The scene draws nothing for a buffer without a texture, but still hides what is below it: the
 * cover of a lock too. And it draws the monitor again and again. */
static void drop_lost_buffers(struct wlr_scene_node *node) {
	if (node->type == WLR_SCENE_NODE_TREE) {
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			drop_lost_buffers(child);
		}
	} else if (node->type == WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(node);
		const struct wlr_client_buffer *client =
		    buffer->buffer != NULL ? wlr_client_buffer_get(buffer->buffer) : NULL;
		if (client != NULL && client->texture == NULL &&
		    !buffer->WLR_PRIVATE.is_single_pixel_buffer) {
			wlr_scene_buffer_set_buffer(buffer, NULL);
		}
	}
}

/* Until the client draws the surface is as wlroots leaves it when an upload fails. */
static void drop_lost_pictures(struct shale_server *server) {
	struct uploading_surface *entry;
	wl_list_for_each(entry, &server->uploads.surfaces, link) {
		if (has_no_picture(entry)) {
			wlr_buffer_unlock(&entry->surface->buffer->base);
			entry->surface->buffer = NULL;
		}
	}
	drop_lost_buffers(&server->scene->tree.node);
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->image_capture_scene != NULL) {
			drop_lost_buffers(&toplevel->image_capture_scene->tree.node);
		}
	}
}

/* The height that shale asks a window or a menu for. Before version 3 a popup gets only one. */
static int *xdg_height(struct wlr_surface *surface) {
	struct wlr_xdg_toplevel *toplevel = wlr_xdg_toplevel_try_from_wlr_surface(surface);
	struct wlr_xdg_popup *popup = wlr_xdg_popup_try_from_wlr_surface(surface);
	if (popup != NULL && wl_resource_get_version(popup->resource) >= 3) {
		return &popup->scheduled.geometry.height;
	}
	return toplevel != NULL ? &toplevel->scheduled.height : NULL;
}

/* A client that has destroyed its buffer has the only picture. Xwayland does so after a second, and
 * gives it when asked. No Wayland protocol asks for a frame, but a new size does: one pixel more,
 * for ASK_MS. One less would take a row from a terminal. A fullscreen window keeps its size, for a
 * game could change its mode. */
static void ask_to_draw(struct uploading_surface *entry) {
	if (!has_no_picture(entry)) {
		return;
	}
	struct wlr_surface *root = wlr_surface_get_root_surface(entry->surface);
	struct wlr_layer_surface_v1 *layer = wlr_layer_surface_v1_try_from_wlr_surface(root);
	struct wlr_session_lock_surface_v1 *lock =
	    wlr_session_lock_surface_v1_try_from_wlr_surface(root);
	struct wlr_xdg_toplevel *xdg = wlr_xdg_toplevel_try_from_wlr_surface(root);
	struct wlr_xdg_surface *base = wlr_xdg_surface_try_from_wlr_surface(root);
	struct wlr_xwayland_surface *x11 = wlr_xwayland_surface_try_from_wlr_surface(root);
	if (x11 != NULL) {
		shale_xwayland_new_buffer(entry->server, x11);
	}
	/* A subsurface can have a buffer in a window that its client has hidden. */
	bool fixed =
	    base != NULL && (!base->initialized || (xdg != NULL && xdg->scheduled.fullscreen));
	int *asks = fixed ? NULL : xdg_height(root);
	int height = layer != NULL || lock != NULL ? root->current.height
		     : asks != NULL		   ? *asks
						   : 0;
	struct uploading_surface *asked;
	wl_list_for_each(asked, &entry->server->uploads.surfaces, link) {
		if (asked->surface != root || asked->asked_height != 0 || height == 0) {
			continue;
		}
		asked->asked_height = height;
		if (layer != NULL) {
			wlr_layer_surface_v1_configure(layer, (uint32_t)root->current.width,
						       (uint32_t)height + 1);
		} else if (lock != NULL) {
			wlr_session_lock_surface_v1_configure(lock, (uint32_t)root->current.width,
							      (uint32_t)height + 1);
		} else {
			*asks = height + 1;
			wlr_xdg_surface_schedule_configure(base);
		}
	}
}

static void right_sizes(struct shale_server *server) {
	struct uploading_surface *entry;
	wl_list_for_each(entry, &server->uploads.surfaces, link) {
		int *asks = xdg_height(entry->surface);
		/* Another height: shale gave the window a new size in the meantime. One that its
		 * client has hidden gets no size now, but wlroots keeps this one for the next time.
		 */
		if (entry->asked_height != 0 && asks != NULL && *asks == entry->asked_height + 1) {
			*asks = entry->asked_height;
			struct wlr_xdg_surface *base =
			    wlr_xdg_surface_try_from_wlr_surface(entry->surface);
			if (base->initialized) {
				wlr_xdg_surface_schedule_configure(base);
			}
		}
		entry->asked_height = 0;
	}
	shale_layer_configure_all(server);
	shale_session_lock_configure_all(server);
}

static int recover(void *data) {
	struct shale_server *server = data;
	struct shale_uploads *uploads = &server->uploads;
	struct uploading_surface *entry;
	if (uploads->asks_to_draw) {
		uploads->asks_to_draw = false;
		right_sizes(server);
		wl_event_source_remove(uploads->recovery);
		uploads->recovery = NULL;
		return 0;
	}
	uploads->recovery_ms = shale_now_msec();
	if (!fx_renderer_replace(server->renderer, server->backend)) {
		uint32_t n = ++uploads->refusals;
		if ((n & (n - 1)) == 0) {
			shale_log_error("no new renderer after a reset of the GPU, try %u", n);
		}
		wl_event_source_timer_update(uploads->recovery, RECOVERY_MS);
		return 0;
	}
	uploads->refusals = 0;
	shale_context_keep(server); /* for the alpha of the surfaces */
	wl_list_for_each(entry, &uploads->surfaces, link) {
		load_again(entry);
	}
	wl_list_for_each(entry, &uploads->surfaces, link) {
		ask_to_draw(entry);
	}
	drop_lost_pictures(server);
	shale_overview_abort(server); /* its texts are gone */
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		shale_output_redraw(output);
		output->mirror_stale = true;
		output->retry_waits = false;
		wlr_output_schedule_frame(output->wlr_output);
	}
	shale_output_wake_again(server, 0);
	/* The only call that gives each output the picture of the cursor again. */
	wlr_cursor_attach_output_layout(server->cursor, server->output_layout);
	shale_transient_seats_cursor_reload(server);
	shale_log_info("a new renderer after a reset of the GPU");
	uploads->asks_to_draw = true; /* the timer ends in both cases */
	wl_event_source_timer_update(uploads->recovery, ASK_MS);
	return 0;
}

/* wlroots says it from within a pass, and again for each pass until there is a new renderer. */
static void handle_lost(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, uploads.lost);
	struct shale_uploads *uploads = &server->uploads;
	if (uploads->recovery != NULL) {
		return;
	}
	if (fx_get_renderer(server->renderer) == NULL) {
		shale_log_error("a reset of the GPU, and this renderer cannot be replaced");
		return;
	}
	uploads->recovery =
	    wl_event_loop_add_timer(wl_display_get_event_loop(server->wl_display), recover, server);
	if (uploads->recovery != NULL) {
		bool again = uploads->recovery_ms != 0 &&
			     shale_now_msec() - uploads->recovery_ms < RECOVERY_MS;
		wl_event_source_timer_update(uploads->recovery, again ? RECOVERY_MS : 1);
	}
}

void shale_context_init(struct shale_server *server) {
	wl_list_init(&server->uploads.surfaces);
	server->uploads.shaders = wl_event_loop_add_timer(
	    wl_display_get_event_loop(server->wl_display), make_shader, server);
	server->uploads.lost.notify = handle_lost;
	wl_signal_add(&server->renderer->events.lost, &server->uploads.lost);
	server->uploads.new_surface.notify = new_surface;
	wl_signal_add(&server->compositor->events.new_surface, &server->uploads.new_surface);
}

void shale_context_finish(struct shale_server *server) {
	wl_list_remove(&server->uploads.new_surface.link);
	wl_list_remove(&server->uploads.lost.link);
	wl_event_source_remove(server->uploads.shaders);
	if (server->uploads.recovery != NULL) {
		wl_event_source_remove(server->uploads.recovery);
	}
	if (server->uploads.idle != NULL) {
		wl_event_source_remove(server->uploads.idle);
	}
}
