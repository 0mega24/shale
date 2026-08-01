#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wlr/render/gles2.h>
#include <wlr/render/pixman.h>
#include <scenefx/render/fx_renderer/fx_renderer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/util/log.h>

#include "ipc.h"

static struct ipc_response resp_ok(char *payload) {
	return (struct ipc_response){IPC_OK, payload};
}

static struct ipc_response resp_err(const char *fmt, ...) {
	char *buf = shale_xmalloc(256);
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, 256, fmt, ap);
	va_end(ap);
	return (struct ipc_response){IPC_EXEC_ERROR, buf};
}

static const char *renderer_name(struct wlr_renderer *renderer) {
	if (renderer == NULL) {
		return "none";
	}
	if (wlr_renderer_is_pixman(renderer)) {
		return "pixman";
	}
	if (wlr_renderer_is_gles2(renderer)) {
		return "gles2";
	}
	if (fx_get_renderer(renderer) != NULL) {
		return "gles2";
	}
	return "unknown";
}

struct blur_excluded_ctx {
	struct shale_server *server;
	int count;
};

static void count_blur_excluded_leaf(struct shale_node *n, void *data) {
	struct blur_excluded_ctx *ctx = data;
	if (n != NULL && n->client != NULL &&
	    shale_node_blur_excluded(ctx->server, n)) {
		ctx->count++;
	}
}

static int count_blur_excluded(struct shale_server *server) {
	struct blur_excluded_ctx ctx = {
	    .server = server,
	    .count = 0,
	};
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			shale_tree_for_each_leaf(
			    d->root, count_blur_excluded_leaf, &ctx);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		count_blur_excluded_leaf(entry->toplevel->node, &ctx);
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		count_blur_excluded_leaf(scratch->toplevel->node, &ctx);
	}
	return ctx.count;
}

static void count_active_blur_leaf(struct shale_node *n, void *data) {
	int *count = data;
	if (n != NULL && n->client != NULL && n->client->blur != NULL &&
	    n->client->blur->node.enabled) {
		(*count)++;
	}
}

static int count_active_blur_nodes(struct shale_server *server) {
	int count = 0;
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			shale_tree_for_each_leaf(
			    d->root, count_active_blur_leaf, &count);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		count_active_blur_leaf(entry->toplevel->node, &count);
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		if (scratch->toplevel->blur != NULL &&
		    scratch->toplevel->blur->node.enabled) {
			count++;
		}
	}
	return count;
}

static char *json_escape_string(const char *s) {
	size_t cap = 64;
	size_t len = 0;
	char *out = shale_xcalloc(1, cap);
	if (s == NULL) {
		return out;
	}
	for (; *s != '\0'; s++) {
		if (len + 3 >= cap) {
			cap *= 2;
			out = shale_xrealloc(out, cap);
		}
		if (*s == '"' || *s == '\\') {
			out[len++] = '\\';
		}
		out[len++] = *s;
		out[len] = '\0';
	}
	return out;
}

static const char *node_flag_name(unsigned int bit) {
	switch (bit) {
	case NODE_FLAG_HIDDEN:
		return "hidden";
	case NODE_FLAG_STICKY:
		return "sticky";
	case NODE_FLAG_PRIVATE:
		return "private";
	case NODE_FLAG_LOCKED:
		return "locked";
	case NODE_FLAG_MARKED:
		return "marked";
	case NODE_FLAG_URGENT:
		return "urgent";
	default:
		return "";
	}
}

/* NACT_MOVE/NACT_RESIZE mutate a floating node's rectangle directly and
 * never go through shale_apply_layout()'s tiled-tree relayout walk (which
 * is where src/tree.c's own node_geometry emit for tiled/monocle leaves
 * lives), so floating move/resize needs its own emit site here. */
static void emit_node_geometry(struct shale_server *server,
			       struct shale_node *n) {
	struct shale_monitor *m = shale_focused_monitor(server);
	struct shale_desktop *d = shale_focused_desktop(server);
	struct shale_event e = {0};
	e.type = EVENT_NODE_GEOMETRY;
	e.monitor_id = m != NULL ? m->id : 0;
	e.desktop_id = d != NULL ? d->id : 0;
	e.node_id = n->id;
	e.geometry = n->rectangle;
	shale_ipc_emit(server, &e);
}

static const char *stack_layer_name(enum shale_layer l) {
	switch (l) {
	case LAYER_BELOW:
		return "below";
	case LAYER_NORMAL:
		return "normal";
	case LAYER_ABOVE:
		return "above";
	}
	return "normal";
}

static unsigned int node_flag_bit(const char *name) {
	if (strcmp(name, "hidden") == 0)
		return NODE_FLAG_HIDDEN;
	if (strcmp(name, "sticky") == 0)
		return NODE_FLAG_STICKY;
	if (strcmp(name, "private") == 0)
		return NODE_FLAG_PRIVATE;
	if (strcmp(name, "locked") == 0)
		return NODE_FLAG_LOCKED;
	if (strcmp(name, "marked") == 0)
		return NODE_FLAG_MARKED;
	if (strcmp(name, "urgent") == 0)
		return NODE_FLAG_URGENT;
	return 0;
}

static const char *dir_name(enum shale_dir d) {
	switch (d) {
	case DIR_NORTH:
		return "north";
	case DIR_WEST:
		return "west";
	case DIR_SOUTH:
		return "south";
	case DIR_EAST:
		return "east";
	}
	return "east";
}

static void emit_node_event(struct shale_server *server,
			    enum shale_event_type type, struct shale_node *n) {
	struct shale_monitor *m = shale_focused_monitor(server);
	struct shale_desktop *d = shale_focused_desktop(server);
	struct shale_event e = {0};
	e.type = type;
	e.monitor_id = m->id;
	e.desktop_id = d->id;
	e.node_id = n != NULL ? n->id : 0;
	shale_ipc_emit(server, &e);
}

static struct ipc_response exec_node(struct shale_server *server,
				     const struct ipc_node_command *cmd) {
	struct shale_node *target =
	    ipc_selector_resolve_node(server, &cmd->target);

	for (int i = 0; i < cmd->action_count; i++) {
		const struct ipc_node_action *act = &cmd->actions[i];
		switch (act->kind) {
		case NACT_FOCUS: {
			struct shale_node *n =
			    ipc_selector_resolve_node(server, &act->sel);
			if (n == NULL) {
				return resp_err("no matching node to focus");
			}
			if (n->client != NULL) {
				shale_focus_toplevel(
				    n->client,
				    shale_toplevel_surface(n->client));
			} else if (shale_is_leaf(n)) {
				struct shale_desktop *d =
				    shale_node_owning_desktop(server, n);
				if (d != NULL) {
					d->focus = n;
					n->accepts_next_client = true;
				}
			} else {
				return resp_err("no matching node to focus");
			}
			emit_node_event(server, EVENT_NODE_FOCUS, n);
			break;
		}
		case NACT_ACTIVATE: {
			struct shale_node *n =
			    ipc_selector_resolve_node(server, &act->sel);
			if (n == NULL || n->client == NULL) {
				return resp_err("no matching node to activate");
			}
			shale_toplevel_set_activated(n->client, true);
			wlr_scene_node_raise_to_top(
			    &n->client->scene_tree->node);
			shale_scene_restack(server);
			emit_node_event(server, EVENT_NODE_ACTIVATE, n);
			break;
		}
		case NACT_TO_DESKTOP: {
			struct shale_desktop *dest =
			    ipc_selector_resolve_desktop_ptr(server, &act->sel);
			if (dest == NULL) {
				return resp_err("no such desktop");
			}
			if (target == NULL)
				return resp_err("no matching node");
			struct shale_toplevel *tl = target->client;
			if (tl == NULL)
				return resp_err("target has no client");

			struct shale_desktop *src_d =
			    shale_node_owning_desktop(server, target);
			struct shale_monitor *src_m =
			    src_d != NULL ? src_d->monitor : NULL;
			if (!shale_tree_move_toplevel_to_desktop(server, tl,
								 dest)) {
				return resp_err(
				    "node has no desktop to transfer from");
			}

			struct shale_event e = {0};
			e.type = EVENT_NODE_TRANSFER;
			e.monitor_id = src_m != NULL ? src_m->id : 0;
			e.desktop_id = src_d != NULL ? src_d->id : 0;
			e.node_id = target->id;
			e.monitor_id_b =
			    dest->monitor != NULL ? dest->monitor->id : 0;
			e.desktop_id_b = dest->id;
			e.node_id_b = target->id;
			shale_ipc_emit(server, &e);
			break;
		}
		case NACT_TO_MONITOR: {
			struct shale_monitor *dest_m =
			    ipc_selector_resolve_monitor_ptr(server, &act->sel);
			if (dest_m == NULL) {
				return resp_err("no such monitor");
			}
			if (dest_m->desk == NULL) {
				return resp_err("monitor has no desktop");
			}
			if (target == NULL)
				return resp_err("no matching node");
			struct shale_toplevel *tl = target->client;
			if (tl == NULL)
				return resp_err("target has no client");

			struct shale_desktop *src_d =
			    shale_node_owning_desktop(server, target);
			struct shale_monitor *src_m =
			    src_d != NULL ? src_d->monitor : NULL;
			if (!shale_tree_move_toplevel_to_desktop(
				server, tl, dest_m->desk)) {
				return resp_err(
				    "node has no desktop to transfer from");
			}

			struct shale_event e = {0};
			e.type = EVENT_NODE_TRANSFER;
			e.monitor_id = src_m != NULL ? src_m->id : 0;
			e.desktop_id = src_d != NULL ? src_d->id : 0;
			e.node_id = target->id;
			e.monitor_id_b = dest_m->id;
			e.desktop_id_b = dest_m->desk->id;
			e.node_id_b = target->id;
			shale_ipc_emit(server, &e);
			break;
		}
		case NACT_TO_NODE: {
			if (target == NULL)
				return resp_err("no matching node");
			struct shale_node *other =
			    ipc_selector_resolve_node(server, &act->sel);
			if (other == NULL || other == target) {
				return resp_err(
				    "no matching node to swallow into");
			}
			struct shale_toplevel *tl = target->client;
			if (tl == NULL)
				return resp_err("target has no client");
			shale_tree_detach_toplevel(server, tl);
			shale_focused_desktop(server)->focus = other;
			shale_tree_reattach_toplevel(server, tl);
			break;
		}
		case NACT_SWAP: {
			if (target == NULL)
				return resp_err("no matching node");
			struct shale_node *other =
			    ipc_selector_resolve_node(server, &act->sel);
			if (other == NULL || other == target) {
				return resp_err(
				    "no matching node to swap with");
			}
			shale_tree_swap_clients(server, target, other);
			emit_node_event(server, EVENT_NODE_SWAP, target);
			break;
		}
		case NACT_FLAG: {
			if (target == NULL)
				return resp_err("no matching node");
			unsigned int bit = node_flag_bit(act->str);
			bool new_val;
			if (act->ivalue == 2)
				new_val = !(target->flags & bit);
			else
				new_val = act->ivalue == 1;
			shale_tree_set_flag(target->client, bit, new_val);
			struct shale_event e = {0};
			struct shale_monitor *m = shale_focused_monitor(server);
			struct shale_desktop *d = shale_focused_desktop(server);
			e.type = EVENT_NODE_FLAG;
			e.monitor_id = m->id;
			e.desktop_id = d->id;
			e.node_id = target->id;
			e.bool_val = new_val;
			snprintf(e.str_val, sizeof(e.str_val), "%s",
				 node_flag_name(bit));
			shale_ipc_emit(server, &e);
			break;
		}
		case NACT_LAYER: {
			if (target == NULL)
				return resp_err("no matching node");
			shale_tree_set_layer(target->client,
					     (enum shale_layer)act->ivalue);
			struct shale_event e = {0};
			e.type = EVENT_NODE_STACK;
			e.node_id = target->id;
			snprintf(
			    e.str_val, sizeof(e.str_val), "%s",
			    stack_layer_name((enum shale_layer)act->ivalue));
			shale_ipc_emit(server, &e);
			break;
		}
		case NACT_STATE: {
			if (target == NULL)
				return resp_err("no matching node");
			struct shale_toplevel *tl = target->client;
			if (tl == NULL)
				return resp_err("target has no client");
			enum shale_node_state want =
			    (enum shale_node_state)act->ivalue;
			enum shale_node_state cur = target->state;
			if (want != cur) {
				if (cur == NODE_FULLSCREEN) {
					shale_tree_set_fullscreen(server, tl,
								  false);
					cur = target->state;
				}
				if (want == NODE_FULLSCREEN) {
					shale_tree_set_fullscreen(server, tl,
								  true);
				} else if (want == NODE_FLOATING &&
					   cur != NODE_FLOATING) {
					shale_tree_float_toplevel(server, tl);
				} else if ((want == NODE_TILED ||
					    want == NODE_PSEUDO_TILED) &&
					   cur == NODE_FLOATING) {
					if (tl->floating_entry != NULL) {
						wl_list_remove(
						    &tl->floating_entry->link);
						free(tl->floating_entry);
						tl->floating_entry = NULL;
					}
					shale_tree_reattach_toplevel(server,
								     tl);
					target->state = want;
					/* shale_tree_reattach_toplevel() only
					 * restructures the BSP tree -- unlike
					 * shale_tree_float_toplevel() above, it
					 * never applies the node's new tiled
					 * geometry to its scene node. Without a
					 * relayout here the window stays at its
					 * old floating position/size on screen
					 * (still structurally tiled) until
					 * something unrelated forces a full
					 * relayout, e.g. mapping another
					 * window. */
					shale_tree_relayout(server);
				} else {
					target->state = want;
				}
				/* Every branch above can change target->state,
				 * which feeds shale_node_effective_blur()'s
				 * state gate (src/tree.c) -- nothing else on
				 * this path re-triggers effects, so without
				 * this a floating->tiled/pseudo_tiled toggle
				 * would leave a stale blur node enabled (or
				 * vice versa) until some unrelated trigger
				 * happened to reapply effects. */
				shale_effects_apply_toplevel(tl);
			}
			struct shale_event e = {0};
			struct shale_monitor *m = shale_focused_monitor(server);
			struct shale_desktop *d = shale_focused_desktop(server);
			e.type = EVENT_NODE_STATE;
			e.monitor_id = m->id;
			e.desktop_id = d->id;
			e.node_id = target->id;
			e.bool_val = true;
			snprintf(e.str_val, sizeof(e.str_val), "%s",
				 want == NODE_TILED	     ? "tiled"
				 : want == NODE_PSEUDO_TILED ? "pseudo_tiled"
				 : want == NODE_FLOATING     ? "floating"
							     : "fullscreen");
			shale_ipc_emit(server, &e);
			break;
		}
		case NACT_PRESEL_DIR:
			if (target == NULL)
				return resp_err("no matching node");
			if (act->ivalue == 1) {
				shale_presel_free(server, target);
			} else {
				if (target->presel == NULL) {
					target->presel = shale_xcalloc(
					    1, sizeof(*target->presel));
					target->presel->split_ratio = 0.5;
				}
				target->presel->split_dir =
				    (enum shale_dir)(int)act->d1;
				shale_presel_update(server, target);
			}
			if (target->presel != NULL) {
				struct shale_event e = {0};
				struct shale_monitor *m =
				    shale_focused_monitor(server);
				struct shale_desktop *d =
				    shale_focused_desktop(server);
				e.type = EVENT_NODE_PRESEL;
				e.monitor_id = m->id;
				e.desktop_id = d->id;
				e.node_id = target->id;
				e.ratio = target->presel->split_ratio;
				snprintf(e.str_val, sizeof(e.str_val), "%s",
					 dir_name(target->presel->split_dir));
				shale_ipc_emit(server, &e);
			}
			break;
		case NACT_PRESEL_RATIO:
			if (target == NULL)
				return resp_err("no matching node");
			if (target->presel == NULL) {
				target->presel =
				    shale_xcalloc(1, sizeof(*target->presel));
				target->presel->split_dir = DIR_EAST;
			}
			target->presel->split_ratio = act->d1;
			shale_presel_update(server, target);
			{
				struct shale_event e = {0};
				struct shale_monitor *m =
				    shale_focused_monitor(server);
				struct shale_desktop *d =
				    shale_focused_desktop(server);
				e.type = EVENT_NODE_PRESEL;
				e.monitor_id = m->id;
				e.desktop_id = d->id;
				e.node_id = target->id;
				e.ratio = target->presel->split_ratio;
				snprintf(e.str_val, sizeof(e.str_val), "%s",
					 dir_name(target->presel->split_dir));
				shale_ipc_emit(server, &e);
			}
			break;
		case NACT_RATIO:
			if (target == NULL || target->parent == NULL) {
				return resp_err(
				    "node has no parent to set a ratio on");
			}
			target->parent->split_ratio = act->d1;
			shale_tree_relayout(server);
			break;
		case NACT_MOVE:
			if (target == NULL || target->state != NODE_FLOATING) {
				return resp_err(
				    "-v/--move only applies to floating nodes");
			}
			target->rectangle.x += (int)act->d1;
			target->rectangle.y += (int)act->d2;
			shale_toplevel_apply_outer_box(target->client,
						       target->rectangle);
			shale_border_update(
			    target->client,
			    shale_toplevel_is_focused(server, target->client));
			emit_node_geometry(server, target);
			break;
		case NACT_RESIZE: {
			if (target == NULL || target->state != NODE_FLOATING) {
				return resp_err("-z/--resize only applies to "
						"floating nodes");
			}
			struct wlr_box box = target->rectangle;
			int dx = (int)act->d1, dy = (int)act->d2;
			if (strcmp(act->str, "left") == 0) {
				box.x += dx;
				box.width -= dx;
			} else if (strcmp(act->str, "right") == 0) {
				box.width += dx;
			} else if (strcmp(act->str, "top") == 0) {
				box.y += dy;
				box.height -= dy;
			} else if (strcmp(act->str, "bottom") == 0) {
				box.height += dy;
			}
			if (box.width < 1)
				box.width = 1;
			if (box.height < 1)
				box.height = 1;
			target->rectangle = box;
			shale_toplevel_apply_outer_box(target->client, box);
			shale_border_update(
			    target->client,
			    shale_toplevel_is_focused(server, target->client));
			emit_node_geometry(server, target);
			break;
		}
		case NACT_FLIP: {
			struct shale_node *tgt =
			    target != NULL && target->parent != NULL
				? target->parent
				: target;
			shale_flip_tree(tgt, (enum shale_flip)act->ivalue);
			shale_tree_relayout(server);
			break;
		}
		case NACT_EQUALIZE:
			shale_equalize_tree(target);
			shale_tree_relayout(server);
			break;
		case NACT_BALANCE:
			shale_balance_tree(target);
			shale_tree_relayout(server);
			break;
		case NACT_CIRCULATE:
			shale_tree_circulate(
			    server, (enum shale_circulate_dir)act->ivalue);
			break;
		case NACT_CLOSE:
			if (target == NULL || target->client == NULL) {
				return resp_err("no matching node");
			}
			shale_toplevel_close(target->client);
			break;
		case NACT_KILL: {
			if (target == NULL || target->client == NULL) {
				return resp_err("no matching node");
			}
			shale_toplevel_kill(target->client);
			break;
		}
		case NACT_INSERT_RECEPTACLE:
			shale_tree_insert_receptacle(server);
			break;
		case NACT_SPLIT:
			if (target == NULL) {
				return resp_err("no matching node");
			}
			if (!shale_tree_split_leaf_even(
				server, target, (enum shale_dir)act->ivalue,
				(int)act->d1)) {
				return resp_err("cannot split node");
			}
			break;
		}
	}

	return resp_ok(NULL);
}

static struct ipc_response exec_desktop(struct shale_server *server,
					const struct ipc_desktop_command *cmd) {
	struct shale_monitor *m = shale_focused_monitor(server);
	struct shale_desktop *d = shale_focused_desktop(server);
	for (int i = 0; i < cmd->action_count; i++) {
		const struct ipc_desktop_action *act = &cmd->actions[i];
		switch (act->kind) {
		case DACT_FOCUS:
		case DACT_ACTIVATE: {
			struct shale_desktop *target =
			    ipc_selector_resolve_desktop_ptr(server, &act->sel);
			if (target == NULL) {
				return resp_err("no such desktop");
			}
			shale_desktop_focus(server, target);
			m = shale_focused_monitor(server);
			d = shale_focused_desktop(server);
			struct shale_event e = {0};
			e.type = EVENT_DESKTOP_FOCUS;
			e.monitor_id = m->id;
			e.desktop_id = d->id;
			shale_ipc_emit(server, &e);
			break;
		}
		case DACT_TO_MONITOR: {
			struct shale_monitor *dest =
			    ipc_selector_resolve_monitor_ptr(server, &act->sel);
			if (dest == NULL) {
				return resp_err("only one monitor exists");
			}
			struct shale_desktop *target =
			    ipc_selector_resolve_desktop_ptr(server,
							     &cmd->target);
			char err[256];
			if (!shale_desktop_move_to_monitor(server, target, dest,
							   err, sizeof(err))) {
				return resp_err("%s", err);
			}
			m = shale_focused_monitor(server);
			d = shale_focused_desktop(server);
			break;
		}
		case DACT_SWAP: {
			struct shale_desktop *target =
			    ipc_selector_resolve_desktop_ptr(server,
							     &cmd->target);
			struct shale_desktop *other =
			    ipc_selector_resolve_desktop_ptr(server, &act->sel);
			char err[256];
			if (!shale_desktop_swap(server, target, other, err,
						sizeof(err))) {
				return resp_err("%s", err);
			}
			m = shale_focused_monitor(server);
			d = shale_focused_desktop(server);
			break;
		}
		case DACT_LAYOUT: {
			bool cycle = strcmp(act->str, "next") == 0 ||
				     strcmp(act->str, "prev") == 0;
			if (cycle) {
				/* Only two layouts exist right now, so
				 * next/prev are equivalent; both are accepted
				 * for grammar fidelity with real bspwm's
				 * `desktop -l next|prev`. */
				d->layout = d->layout == DESKTOP_TILED
						? DESKTOP_MONOCLE
						: DESKTOP_TILED;
			} else {
				d->layout = strcmp(act->str, "monocle") == 0
						? DESKTOP_MONOCLE
						: DESKTOP_TILED;
			}
			shale_tree_relayout(server);
			{
				struct shale_event e = {0};
				e.type = EVENT_DESKTOP_LAYOUT;
				e.monitor_id = m->id;
				e.desktop_id = d->id;
				snprintf(e.str_val, sizeof(e.str_val), "%s",
					 d->layout == DESKTOP_MONOCLE
					     ? "monocle"
					     : "tiled");
				shale_ipc_emit(server, &e);
			}
			break;
		}
		case DACT_RENAME:
			snprintf(d->name, sizeof(d->name), "%s", act->str);
			break;
		case DACT_REMOVE: {
			struct shale_desktop *target =
			    ipc_selector_resolve_desktop_ptr(server,
							     &cmd->target);
			char err[256];
			if (!shale_desktop_remove(server, target, err,
						  sizeof(err))) {
				return resp_err("%s", err);
			}
			m = shale_focused_monitor(server);
			d = shale_focused_desktop(server);
			break;
		}
		case DACT_RESET:
			if (d->root != NULL) {
				return resp_err(
				    "desktop is not empty, cannot reset");
			}
			shale_tree_insert_receptacle(server);
			break;
		case DACT_ADD_VOID: {
			struct shale_node *target =
			    ipc_selector_resolve_node(server, &act->sel);
			if (target == NULL &&
			    shale_focused_desktop(server)->root != NULL) {
				return resp_err("no matching node");
			}
			if (!shale_tree_insert_void(server, target)) {
				return resp_err("cannot add void space");
			}
		} break;
		}
	}
	return resp_ok(NULL);
}

static struct shale_output *first_output(struct shale_server *server) {
	if (wl_list_empty(&server->outputs)) {
		return NULL;
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) { return output; }
	return NULL;
}

static struct ipc_response exec_monitor(struct shale_server *server,
					const struct ipc_monitor_command *cmd) {
	struct shale_monitor *m = shale_focused_monitor(server);
	for (int i = 0; i < cmd->action_count; i++) {
		const struct ipc_monitor_action *act = &cmd->actions[i];
		switch (act->kind) {
		case MACT_FOCUS: {
			struct shale_monitor *target =
			    ipc_selector_resolve_monitor_ptr(server, &act->sel);
			if (target == NULL) {
				return resp_err("no such monitor");
			}
			shale_monitor_focus(server, target);
			m = shale_focused_monitor(server);
			struct shale_event e = {0};
			e.type = EVENT_MONITOR_FOCUS;
			e.monitor_id = m->id;
			shale_ipc_emit(server, &e);
			break;
		}
		case MACT_RESET_DESKTOPS: {
			char err[256];
			if (!shale_monitor_reset_desktops(server, m, act->names,
							  act->name_count, err,
							  sizeof(err))) {
				return resp_err("%s", err);
			}
		} break;
		case MACT_ADD_DESKTOPS:
			for (int j = 0; j < act->name_count; j++) {
				shale_monitor_add_desktop(server, m,
							  act->names[j]);
			}
			break;
		case MACT_REORDER_DESKTOPS: {
			char err[256];
			if (!shale_monitor_reorder_desktops(m, act->names,
							    act->name_count,
							    err, sizeof(err))) {
				return resp_err("%s", err);
			}
		} break;
		case MACT_SWAP: {
			struct shale_monitor *other =
			    ipc_selector_resolve_monitor_ptr(server, &act->sel);
			char err[256];
			if (!shale_monitor_swap_desktops(server, m, other, err,
							 sizeof(err))) {
				return resp_err("%s", err);
			}
			m = shale_focused_monitor(server);
			break;
		}
		case MACT_RENAME:
			snprintf(m->name, sizeof(m->name), "%s", act->str);
			break;
		case MACT_MODE: {
			struct shale_output *output =
			    m->output != NULL ? m->output
					      : first_output(server);
			if (output == NULL)
				return resp_err("no monitor available");
			int w = 0, h = 0;
			double rate = 0;
			if (sscanf(act->str, "%dx%d@%lf", &w, &h, &rate) < 2) {
				return resp_err("invalid mode '%s'", act->str);
			}
			struct wlr_output_state state;
			wlr_output_state_init(&state);
			wlr_output_state_set_custom_mode(&state, w, h,
							 (int)(rate * 1000));
			wlr_output_commit_state(output->wlr_output, &state);
			wlr_output_state_finish(&state);
			shale_output_update_monitor_rect(server, output);
			break;
		}
		case MACT_SCALE: {
			struct shale_output *output =
			    m->output != NULL ? m->output
					      : first_output(server);
			if (output == NULL)
				return resp_err("no monitor available");
			struct wlr_output_state state;
			wlr_output_state_init(&state);
			wlr_output_state_set_scale(&state, act->scale);
			wlr_output_commit_state(output->wlr_output, &state);
			wlr_output_state_finish(&state);
			shale_output_update_monitor_rect(server, output);
			break;
		}
		case MACT_POS: {
			struct shale_output *output =
			    m->output != NULL ? m->output
					      : first_output(server);
			if (output == NULL)
				return resp_err("no monitor available");
			wlr_output_layout_add(server->output_layout,
					      output->wlr_output, act->x,
					      act->y);
			shale_output_update_monitor_rect(server, output);
			break;
		}
		}
	}
	return resp_ok(NULL);
}

static void append_line(char **buf, size_t *cap, const char *value) {
	size_t need = strlen(*buf) + strlen(value) + 2;
	if (need > *cap) {
		while (need > *cap) {
			*cap *= 2;
		}
		*buf = shale_xrealloc(*buf, *cap);
	}
	strcat(*buf, value);
	strcat(*buf, "\n");
}

static char *list_desktops(struct shale_server *server,
			   struct shale_monitor *scope_m,
			   struct shale_desktop *scope_d) {
	size_t cap = 256;
	char *buf = shale_xcalloc(1, cap);
	if (scope_d != NULL) {
		append_line(&buf, &cap,
			    scope_d->name[0] != '\0' ? scope_d->name : "0");
		return buf;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (scope_m != NULL && m != scope_m) {
			continue;
		}
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			append_line(&buf, &cap,
				    d->name[0] != '\0' ? d->name : "0");
		}
	}
	return buf;
}

static char *list_monitors(struct shale_server *server,
			   struct shale_monitor *scope_m,
			   struct shale_desktop *scope_d) {
	size_t cap = 256;
	char *buf = shale_xcalloc(1, cap);
	if (scope_d != NULL) {
		scope_m = scope_d->monitor;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (scope_m != NULL && m != scope_m) {
			continue;
		}
		append_line(&buf, &cap, m->name[0] != '\0' ? m->name : "0");
	}
	return buf;
}

static void append_node_ids_from_desktop(char **buf, size_t *cap,
					 struct shale_desktop *desktop) {
	for (struct shale_node *leaf = shale_first_extrema(desktop->root);
	     leaf != NULL; leaf = shale_next_leaf(leaf, desktop->root)) {
		char line[32];
		snprintf(line, sizeof(line), "0x%x", leaf->id);
		append_line(buf, cap, line);
	}
}

static bool node_matches_query_scope(struct shale_server *server,
				     struct shale_node *n,
				     struct shale_monitor *scope_m,
				     struct shale_desktop *scope_d) {
	if (scope_m == NULL && scope_d == NULL) {
		return true;
	}
	struct shale_desktop *node_d = shale_node_owning_desktop(server, n);
	if (node_d != NULL) {
		return (scope_d == NULL || node_d == scope_d) &&
		       (scope_m == NULL || node_d->monitor == scope_m);
	}
	if (n->client == NULL || n->client->floating_entry == NULL) {
		return false;
	}
	struct shale_monitor *node_m =
	    shale_toplevel_monitor(server, n->client);
	if (scope_m != NULL && node_m != scope_m) {
		return false;
	}
	return scope_d == NULL || (node_m != NULL && node_m->desk == scope_d);
}

/* append_node_ids_from_desktop() only walks each desktop's tiled BSP tree
 * -- floating nodes are detached from that tree while floating (docs/
 * ipc.md's "Deliberate bspc divergence" note, which documents this same
 * omission for plain `query -T`) and live in server->floating.entries
 * instead, so `query -N`/--nodes silently omitted them entirely (found via
 * a real Nemo dialog: reachable and fully styled via `query -T -n <id>`/
 * `query -S`, invisible to `query -N`, which made it look untracked when
 * it wasn't). Mirrors ipc_json_stack()'s floating.entries walk above, but
 * scope-filtered like everything else `query -N` returns. */
static void append_floating_node_ids(char **buf, size_t *cap,
				     struct shale_server *server,
				     struct shale_monitor *scope_m,
				     struct shale_desktop *scope_d) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_node *n = entry->toplevel->node;
		if (n == NULL) {
			continue;
		}
		if (!node_matches_query_scope(server, n, scope_m, scope_d)) {
			continue;
		}
		char line[32];
		snprintf(line, sizeof(line), "0x%x", n->id);
		append_line(buf, cap, line);
	}
}

static struct ipc_response exec_query(struct shale_server *server,
				      const struct ipc_query_command *cmd) {
	struct shale_monitor *scope_m = NULL;
	struct shale_desktop *scope_d = NULL;
	if (cmd->has_m_sel) {
		scope_m = ipc_selector_resolve_monitor_ptr(server, &cmd->m_sel);
		if (scope_m == NULL) {
			return resp_err("no such monitor");
		}
	}
	if (cmd->has_d_sel) {
		scope_d = ipc_selector_resolve_desktop_ptr(server, &cmd->d_sel);
		if (scope_d == NULL ||
		    (scope_m != NULL && scope_d->monitor != scope_m)) {
			return resp_err("no such desktop");
		}
	}
	struct shale_desktop *d =
	    scope_d != NULL ? scope_d
			    : (scope_m != NULL ? scope_m->desk
					       : shale_focused_desktop(server));
	struct shale_node *scope_node = d != NULL ? d->root : NULL;
	if (cmd->has_n_sel) {
		scope_node = ipc_selector_resolve_node(server, &cmd->n_sel);
		if (scope_node == NULL) {
			return resp_err("no such node");
		}
		if (!node_matches_query_scope(server, scope_node, scope_m,
					      scope_d)) {
			return resp_err("no such node");
		}
	}

	if (cmd->tree) {
		return resp_ok(ipc_json_tree(server, scope_node));
	}
	if (cmd->nodes) {
		size_t cap = 256;
		char *buf = shale_xcalloc(1, cap);
		if (cmd->has_n_sel && scope_node != NULL) {
			char line[32];
			snprintf(line, sizeof(line), "0x%x", scope_node->id);
			append_line(&buf, &cap, line);
		} else if (scope_d != NULL) {
			append_node_ids_from_desktop(&buf, &cap, scope_d);
			append_floating_node_ids(&buf, &cap, server, scope_m,
						 scope_d);
		} else {
			for (struct shale_monitor *m = server->mon_head;
			     m != NULL; m = m->next) {
				if (scope_m != NULL && m != scope_m) {
					continue;
				}
				for (struct shale_desktop *desktop =
					 m->desk_head;
				     desktop != NULL; desktop = desktop->next) {
					append_node_ids_from_desktop(&buf, &cap,
								     desktop);
				}
			}
			append_floating_node_ids(&buf, &cap, server, scope_m,
						 scope_d);
		}
		return resp_ok(buf);
	}
	if (cmd->desktops) {
		return resp_ok(list_desktops(server, scope_m, scope_d));
	}
	if (cmd->monitors) {
		if (cmd->json) {
			return resp_ok(
			    ipc_json_monitors(server, scope_m, scope_d));
		}
		return resp_ok(list_monitors(server, scope_m, scope_d));
	}
	if (cmd->history) {
		return resp_ok(ipc_json_history(server));
	}
	if (cmd->stack) {
		return resp_ok(ipc_json_stack(server));
	}
	if (cmd->windows) {
		return resp_ok(
		    ipc_json_windows(server, scope_m, scope_d, scope_node));
	}
	if (cmd->effects) {
		char *buf = shale_xcalloc(1, 4096);
		const char *rname = renderer_name(server->renderer);
		bool corner_sdf_enabled =
		    shale_config_get_bool(server, "corner.sdf.enabled", false);
		const char *corner_visual =
		    strcmp(rname, "gles2") == 0 && corner_sdf_enabled
			? "sdf"
			: "scenefx";
		struct shale_desktop *focused_desktop =
		    shale_focused_desktop(server);
		bool opacity_enabled = shale_config_get_bool_for_desktop(
		    server, focused_desktop, "opacity.enabled", true);
		double opacity_default = shale_config_get_double_for_desktop(
		    server, focused_desktop, "opacity.default", 1.0);
		if (opacity_default < 0.0) {
			opacity_default = 0.0;
		}
		if (opacity_default > 1.0) {
			opacity_default = 1.0;
		}
		int corner_radius = shale_config_get_int_for_desktop(
		    server, d, "corner.radius", 0);
		if (corner_radius < 0) {
			corner_radius = 0;
		}
		bool blur_enabled = shale_config_get_bool_for_desktop(
		    server, d, "blur.enabled", false);
		int blur_strength = shale_config_get_int_for_desktop(
		    server, d, "blur.strength", 0);
		if (blur_strength < 0) {
			blur_strength = 0;
		}
		char *blur_exclude = json_escape_string(
		    shale_config_get_for_desktop(server, d, "blur.exclude"));
		int blur_excluded = count_blur_excluded(server);
		int animation_window_open = shale_config_get_int_for_desktop(
		    server, d, "animation.window_open", 0);
		int animation_window_close = shale_config_get_int_for_desktop(
		    server, d, "animation.window_close", 0);
		int animation_move = shale_config_get_int_for_desktop(
		    server, d, "animation.move", 0);
		int animation_resize = shale_config_get_int_for_desktop(
		    server, d, "animation.resize", 0);
		int animation_workspace = shale_config_get_int_for_desktop(
		    server, d, "animation.workspace", 0);
		if (animation_window_open < 0) {
			animation_window_open = 0;
		}
		if (animation_window_close < 0) {
			animation_window_close = 0;
		}
		if (animation_move < 0) {
			animation_move = 0;
		}
		if (animation_resize < 0) {
			animation_resize = 0;
		}
		if (animation_workspace < 0) {
			animation_workspace = 0;
		}
		const char *animation_profile = shale_config_get_for_desktop(
		    server, d, "animation.profile");
		if (animation_profile == NULL || animation_profile[0] == '\0') {
			animation_profile = "default";
		}
		snprintf(
		    buf, 4096,
		    "{\"version\":2,\"type\":\"effects\",\"renderer\":\"%s\","
		    "\"scenefx_version\":\"0.5.0\","
		    "\"opacity\":{\"enabled\":%s,\"default\":%.4f},"
		    "\"blur\":{\"enabled\":%s,\"strength\":%d,\"exclude\":\"%"
		    "s\","
		    "\"excluded\":%d},"
		    "\"corner\":{\"configured_radius\":%d,\"visual\":\"%s\"},"
		    "\"animation\":{\"enabled\":%s,\"window_open\":%d,"
		    "\"window_close\":%d,\"move\":%d,\"resize\":%d,"
		    "\"workspace\":%d,\"profile\":\"%s\"}}",
		    rname, opacity_enabled ? "true" : "false", opacity_default,
		    blur_enabled ? "true" : "false", blur_strength,
		    blur_exclude, blur_excluded, corner_radius, corner_visual,
		    animation_window_open > 0 || animation_window_close > 0 ||
			    animation_move > 0 || animation_resize > 0 ||
			    animation_workspace > 0
			? "true"
			: "false",
		    animation_window_open, animation_window_close,
		    animation_move, animation_resize, animation_workspace,
		    animation_profile);
		free(blur_exclude);
		return resp_ok(buf);
	}
	if (cmd->perf) {
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		uint64_t now_ns = (uint64_t)now.tv_sec * 1000000000ull +
				  (uint64_t)now.tv_nsec;
		double uptime_s =
		    server->perf.start_ns != 0
			? (double)(now_ns - server->perf.start_ns) / 1e9
			: 0.0;
		double avg_commit_us =
		    server->perf.frames != 0
			? (double)server->perf.commit_ns_total /
			      (double)server->perf.frames / 1e3
			: 0.0;
		double max_commit_us = (double)server->perf.commit_ns_max / 1e3;
		double fps = uptime_s > 0.0
				 ? (double)server->perf.frames / uptime_s
				 : 0.0;
		int blur_active = count_active_blur_nodes(server);
		char *buf = shale_xcalloc(1, 512);
		snprintf(buf, 512,
			 "{\"version\":2,\"type\":\"perf\","
			 "\"uptime_s\":%.2f,\"frames\":%llu,\"fps\":%.2f,"
			 "\"commit_us\":{\"avg\":%.3f,\"max\":%.3f},"
			 "\"blur_nodes_active\":%d}",
			 uptime_s, (unsigned long long)server->perf.frames, fps,
			 avg_commit_us, max_commit_us, blur_active);
		return resp_ok(buf);
	}
	return resp_err("query requires at least one output flag");
}

static struct ipc_response exec_rule(struct shale_server *server,
				     const struct ipc_rule_command *cmd) {
	switch (cmd->verb) {
	case RULE_ADD:
		shale_rule_add(server, cmd->pattern, cmd->options_raw);
		shale_rule_effects_reapply_all(server);
		return resp_ok(NULL);
	case RULE_REMOVE:
		if (strcmp(cmd->remove_arg, "all") == 0) {
			shale_rule_remove_all(server);
			shale_rule_effects_reapply_all(server);
			return resp_ok(NULL);
		} else {
			char *end;
			unsigned long idx = strtoul(cmd->remove_arg, &end, 10);
			if (*end != '\0' ||
			    !shale_rule_remove(server, (uint32_t)idx)) {
				return resp_err("no such rule '%s'",
						cmd->remove_arg);
			}
			shale_rule_effects_reapply_all(server);
			return resp_ok(NULL);
		}
	case RULE_LIST: {
		char buf[4096] = "";
		struct shale_rule *rule;
		wl_list_for_each(rule, &server->rules.rules, link) {
			char line[sizeof(rule->pattern) +
				  sizeof(rule->options) + 32];
			snprintf(line, sizeof(line), "%u: %s %s\n", rule->index,
				 rule->pattern, rule->options);
			strncat(buf, line, sizeof(buf) - strlen(buf) - 1);
		}
		return resp_ok(strdup(buf));
	}
	}
	return resp_err("unknown rule verb");
}

static struct ipc_response exec_config(struct shale_server *server,
				       const struct ipc_config_command *cmd) {
	struct shale_monitor *scope_m = NULL;
	struct shale_desktop *scope_d = NULL;
	if (cmd->has_scope) {
		if (cmd->scope_is_monitor) {
			scope_m = ipc_selector_resolve_monitor_ptr(server,
								   &cmd->scope);
			if (scope_m == NULL) {
				return resp_err("no such monitor");
			}
		} else {
			scope_d = ipc_selector_resolve_desktop_ptr(server,
								   &cmd->scope);
			if (scope_d == NULL) {
				return resp_err("no such desktop");
			}
		}
	}
	if (cmd->has_value) {
		if (cmd->has_scope) {
			if (strcmp(cmd->key, "xwayland.enabled") == 0) {
				return resp_err(
				    "xwayland.enabled cannot be scoped");
			}
			if (scope_m != NULL) {
				shale_config_set_for_monitor(
				    server, scope_m, cmd->key, cmd->value);
			} else {
				shale_config_set_for_desktop(
				    server, scope_d, cmd->key, cmd->value);
			}
			if (scope_m != NULL) {
				shale_tree_relayout_monitor(server, scope_m);
			} else if (scope_d != NULL &&
				   scope_d->monitor != NULL) {
				shale_tree_relayout_monitor(server,
							    scope_d->monitor);
			}
			shale_effects_apply_all(server);
			return resp_ok(NULL);
		}
		shale_config_set(server, cmd->key, cmd->value);
		if (strcmp(cmd->key, "xwayland.enabled") == 0 &&
		    !shale_xwayland_update(server)) {
			return resp_err("failed to update xwayland");
		}
		shale_tree_relayout(server);
		shale_effects_apply_all(server);
		return resp_ok(NULL);
	}
	if (cmd->has_scope) {
		const char *v = scope_m != NULL
				    ? shale_config_get_for_monitor(
					  server, scope_m, cmd->key)
				    : shale_config_get_for_desktop(
					  server, scope_d, cmd->key);
		if (v == NULL) {
			return resp_err("unknown config key '%s'", cmd->key);
		}
		return resp_ok(strdup(v));
	}
	const char *v = shale_config_get(server, cmd->key);
	if (v == NULL) {
		return resp_err("unknown config key '%s'", cmd->key);
	}
	return resp_ok(strdup(v));
}

/* Deferred so execv() doesn't run before this request's response is written
 * back. */
static void restart_hard_idle(void *data) {
	struct shale_server *server = data;
	shale_child_terminate_all(server);
	wl_display_destroy_clients(server->wl_display);
	execv("/proc/self/exe", server->restart_argv);
	shale_log_error("wm --restart-hard: execv failed, exiting");
	exit(1);
}

static struct ipc_response exec_wm(struct shale_server *server,
				   const struct ipc_wm_command *cmd) {
	switch (cmd->verb) {
	case WM_DUMP_STATE:
		return resp_ok(shale_wm_dump_state(server));
	case WM_LOAD_STATE: {
		char load_err[256];
		if (!shale_wm_load_state(server, cmd->arg, load_err,
					 sizeof(load_err))) {
			return resp_err("%s", load_err);
		}
		return resp_ok(NULL);
	}
	case WM_RESTART:
		/* the compositor is the display server, so this resets policy
		 * state instead of re-exec'ing */
		shale_config_reset(server);
		shale_rule_remove_all(server);
		shale_bindings_remove_all(server);
		shale_bindings_add_defaults(server);
		shale_tree_relayout(server);
		shale_effects_apply_all(server);
		return resp_ok(NULL);
	case WM_RESTART_HARD: {
		struct wl_event_loop *loop =
		    wl_display_get_event_loop(server->wl_display);
		wl_event_loop_add_idle(loop, restart_hard_idle, server);
		return resp_ok(NULL);
	}
	case WM_QUIT:
		wl_display_terminate(server->wl_display);
		return resp_ok(NULL);
	case WM_GET_STATUS:
		return resp_ok(shale_ipc_build_report(server));
	case WM_BIND: {
		char *argv[SHALE_MAX_BIND_ARGS];
		for (int i = 0; i < cmd->command_argc; i++) {
			argv[i] = (char *)cmd->command_argv[i];
		}
		char bind_err[256];
		if (!shale_bindings_add(server, cmd->combo, argv,
					cmd->command_argc, bind_err,
					sizeof(bind_err))) {
			return resp_err("%s", bind_err);
		}
		return resp_ok(NULL);
	}
	case WM_UNBIND:
		if (!shale_bindings_remove(server, cmd->arg)) {
			return resp_err("no such binding '%s'", cmd->arg);
		}
		return resp_ok(NULL);
	case WM_BINDS:
		return resp_ok(shale_bindings_list(server));
	}
	return resp_err("unknown wm verb");
}

static struct ipc_response
exec_scratchpad(struct shale_server *server,
		const struct ipc_scratchpad_command *cmd) {
	switch (cmd->verb) {
	case SCRATCH_TOGGLE:
		if (cmd->last) {
			shale_scratchpad_toggle_last(server);
		} else {
			shale_scratchpad_toggle(
			    server, cmd->has_profile ? cmd->profile : NULL);
		}
		return resp_ok(NULL);
	case SCRATCH_HIDE:
		shale_scratchpad_hide_all(
		    server, cmd->has_profile ? cmd->profile : NULL);
		return resp_ok(NULL);
	case SCRATCH_HIDE_FOCUSED:
		shale_scratchpad_hide_focused(server);
		return resp_ok(NULL);
	case SCRATCH_CLOSE: {
		struct shale_scratchpad_entry *entry, *tmp;
		wl_list_for_each_safe(entry, tmp, &server->scratchpad.entries,
				      link) {
			bool match;
			if (cmd->has_profile) {
				match =
				    strcmp(entry->profile, cmd->profile) == 0;
			} else {
				struct wlr_surface *focused =
				    server->seat->keyboard_state
					.focused_surface;
				match = shale_toplevel_surface(
					    entry->toplevel) == focused;
			}
			if (match) {
				shale_toplevel_close(entry->toplevel);
			}
		}
		return resp_ok(NULL);
	}
	case SCRATCH_CYCLE:
		shale_scratchpad_cycle(server);
		return resp_ok(NULL);
	case SCRATCH_LIST_PROFILES: {
		char buf[2048];
		shale_scratchpad_list_profiles(server, buf, sizeof(buf));
		return resp_ok(strdup(buf));
	}
	case SCRATCH_PROMOTE: {
		char err[256];
		if (!shale_scratchpad_promote(
			server, cmd->has_profile ? cmd->profile : NULL,
			cmd->last, err, sizeof(err))) {
			return resp_err("%s", err);
		}
		return resp_ok(NULL);
	}
	}
	return resp_err("unknown scratchpad verb");
}

static struct ipc_response
exec_easymotion(struct shale_server *server,
		const struct ipc_easymotion_command *cmd) {
	char err[256];
	if (!shale_easymotion_begin(server, cmd->action, err, sizeof(err))) {
		return resp_err("%s", err);
	}
	return resp_ok(NULL);
}

static struct ipc_response
exec_subscribe(struct shale_server *server,
	       const struct ipc_subscribe_command *cmd,
	       struct shale_ipc_connection *conn) {
	(void)server;
	if (conn == NULL) {
		return resp_err("subscribe requires a persistent connection");
	}
	conn->subscribed = true;
	conn->json = cmd->json;
	conn->event_filter_count =
	    cmd->event_type_count < 32 ? cmd->event_type_count : 32;
	for (int i = 0; i < conn->event_filter_count; i++) {
		snprintf(conn->event_filter[i], sizeof(conn->event_filter[i]),
			 "%s", cmd->event_types[i]);
	}
	return resp_ok(NULL);
}

struct ipc_response ipc_exec(struct shale_server *server,
			     const struct ipc_command *cmd,
			     struct shale_ipc_connection *conn) {
	switch (cmd->subject) {
	case SUBJ_NODE:
		return exec_node(server, &cmd->u.node);
	case SUBJ_DESKTOP:
		return exec_desktop(server, &cmd->u.desktop);
	case SUBJ_MONITOR:
		return exec_monitor(server, &cmd->u.monitor);
	case SUBJ_QUERY:
		return exec_query(server, &cmd->u.query);
	case SUBJ_RULE:
		return exec_rule(server, &cmd->u.rule);
	case SUBJ_CONFIG:
		return exec_config(server, &cmd->u.config);
	case SUBJ_WM:
		return exec_wm(server, &cmd->u.wm);
	case SUBJ_EASYMOTION:
		return exec_easymotion(server, &cmd->u.easymotion);
	case SUBJ_SCRATCHPAD:
		return exec_scratchpad(server, &cmd->u.scratchpad);
	case SUBJ_SUBSCRIBE:
		return exec_subscribe(server, &cmd->u.subscribe, conn);
	}
	return resp_err("unknown subject");
}
