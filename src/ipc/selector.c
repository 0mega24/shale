// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "ipc.h"

#define MAX_CANDIDATES 256

static bool node_matches_filters(struct shale_node *n, const struct ipc_selector *sel) {
	const struct shale_toplevel *window = n->client;
	unsigned int flags = window != NULL ? window->flags : 0;
	for (int i = 0; i < sel->filter_count; i++) {
		bool val;
		switch (sel->filters[i].filt) {
		case FILT_FLOATING:
			val = window != NULL && window->state == NODE_FLOATING;
			break;
		case FILT_TILED:
			val = shale_node_is_tiled(n);
			break;
		case FILT_HIDDEN:
			val = (flags & NODE_FLAG_HIDDEN) != 0;
			break;
		case FILT_URGENT:
			val = (flags & NODE_FLAG_URGENT) != 0;
			break;
		case FILT_LEAF:
			val = shale_is_leaf(n);
			break;
		case FILT_WINDOW:
			val = window != NULL;
			break;
		case FILT_STICKY:
			val = (flags & NODE_FLAG_STICKY) != 0;
			break;
		case FILT_LOCKED:
			val = (flags & NODE_FLAG_LOCKED) != 0;
			break;
		case FILT_MARKED:
			val = (flags & NODE_FLAG_MARKED) != 0;
			break;
		default:
			val = true;
		}
		if (sel->filters[i].negate) {
			val = !val;
		}
		if (!val) {
			return false;
		}
	}
	return true;
}

static int gather_candidates(struct shale_server *server, struct shale_node **out, int max) {
	int n = 0;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			for (struct shale_node *leaf = shale_first_extrema(d->root); leaf != NULL;
			     leaf = shale_next_leaf(leaf, d->root)) {
				if (n < max) {
					out[n++] = leaf;
				}
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->toplevel->node != NULL && n < max) {
			out[n++] = entry->toplevel->node;
		}
	}
	return n;
}

static struct shale_subspace *node_subspace(struct shale_server *server, struct shale_node *node) {
	struct shale_subspace *subspace = shale_node_owning_subspace(server, node);
	if (subspace == NULL && node != NULL && node->client != NULL &&
	    node->client->floating_entry != NULL) {
		subspace = node->client->floating_entry->subspace;
	}
	return subspace;
}

static bool node_is_visible(struct shale_server *server, struct shale_node *node) {
	return shale_node_drawn(node_subspace(server, node), node);
}

static struct shale_node *focused_node(struct shale_server *server, struct shale_node **candidates,
				       int candidate_count) {
	if (server->focused_toplevel != NULL && server->focused_toplevel->node != NULL) {
		return server->focused_toplevel->node;
	}
	struct wlr_surface *focused = NULL;
	if (server->seat != NULL) {
		focused = server->seat->keyboard_state.focused_surface;
	}
	if (focused != NULL) {
		for (int i = 0; i < candidate_count; i++) {
			if (candidates[i]->client != NULL &&
			    shale_toplevel_surface(candidates[i]->client) == focused) {
				return candidates[i];
			}
		}
	}
	struct shale_subspace *subspace = shale_focused_subspace(server);
	return subspace != NULL ? subspace->focus : NULL;
}

struct interval {
	int start;
	int end;
};

/* 0 when they overlap. Two that only touch, as tiles without a gap do, have 1. */
static int interval_gap(struct interval a, struct interval b) {
	if (a.end <= b.start) {
		return b.start - a.end + 1;
	}
	if (b.end <= a.start) {
		return a.start - b.end + 1;
	}
	return 0;
}

static struct shale_node *resolve_direction(struct shale_server *server,
					    const struct ipc_selector *sel,
					    struct shale_node **candidates, int candidate_count) {
	struct shale_node *focus = focused_node(server, candidates, candidate_count);
	if (focus == NULL) {
		return NULL;
	}
	struct shale_subspace *focus_subspace = node_subspace(server, focus);
	struct shale_monitor *focus_monitor =
	    focus_subspace != NULL ? focus_subspace->monitor : NULL;
	bool cross_monitor = shale_config_get_bool_for_subspace(server, focus_subspace,
								"navigation.cross_monitor", false);
	int fx = focus->rectangle.x + focus->rectangle.width / 2;
	int fy = focus->rectangle.y + focus->rectangle.height / 2;

	struct shale_node *best = NULL;
	int best_gap = 0;
	long best_primary = 0;
	long best_secondary = 0;
	for (int i = 0; i < candidate_count; i++) {
		struct shale_node *candidate = candidates[i];
		if (candidate == focus || !node_is_visible(server, candidate) ||
		    !node_matches_filters(candidate, sel)) {
			continue;
		}
		if (sel->local && node_subspace(server, candidate) != focus_subspace) {
			continue;
		}
		struct shale_subspace *candidate_subspace = node_subspace(server, candidate);
		if (!cross_monitor && candidate_subspace != NULL &&
		    candidate_subspace->monitor != focus_monitor) {
			continue;
		}
		int cx = candidate->rectangle.x + candidate->rectangle.width / 2;
		int cy = candidate->rectangle.y + candidate->rectangle.height / 2;
		bool in_dir;
		switch (sel->dir) {
		case DIR_WEST:
			in_dir = cx < fx;
			break;
		case DIR_EAST:
			in_dir = cx > fx;
			break;
		case DIR_NORTH:
			in_dir = cy < fy;
			break;
		case DIR_SOUTH:
			in_dir = cy > fy;
			break;
		default:
			in_dir = false;
		}
		if (!in_dir) {
			continue;
		}
		bool horizontal = sel->dir == DIR_WEST || sel->dir == DIR_EAST;
		long primary = horizontal ? labs((long)cx - fx) : labs((long)cy - fy);
		long secondary = horizontal ? labs((long)cy - fy) : labs((long)cx - fx);
		int gap = horizontal
			      ? interval_gap(
				    (struct interval){focus->rectangle.y,
						      focus->rectangle.y + focus->rectangle.height},
				    (struct interval){candidate->rectangle.y,
						      candidate->rectangle.y +
							  candidate->rectangle.height})
			      : interval_gap(
				    (struct interval){focus->rectangle.x,
						      focus->rectangle.x + focus->rectangle.width},
				    (struct interval){candidate->rectangle.x,
						      candidate->rectangle.x +
							  candidate->rectangle.width});
		bool better = best == NULL;
		if (!better && (gap == 0) != (best_gap == 0)) {
			better = gap == 0;
		} else if (!better &&
			   ((gap == best_gap &&
			     (primary < best_primary ||
			      (primary == best_primary && secondary < best_secondary))) ||
			    (gap != 0 && best_gap != 0 &&
			     (gap < best_gap || (gap == best_gap && primary < best_primary))))) {
			better = true;
		}
		if (better) {
			best = candidate;
			best_gap = gap;
			best_primary = primary;
			best_secondary = secondary;
		}
	}
	return best;
}

bool ipc_parse_id(const char *text, int base, uint32_t *id) {
	char *end;
	unsigned long value = strtoul(text, &end, base);
	*id = (uint32_t)value;
	return end != text && *end == '\0' && value <= UINT32_MAX;
}

/* NULL also for a window in the scratchpad, which is in no subspace. */
static struct shale_node *find_window(struct shale_server *server, uint32_t id) {
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->id == id && toplevel->node != NULL) {
			return shale_tree_find_node(server, toplevel->node->id);
		}
	}
	return NULL;
}

struct shale_node *ipc_selector_resolve_node(struct shale_server *server,
					     const struct ipc_selector *sel) {
	struct shale_node *candidates[MAX_CANDIDATES];
	int ncand = gather_candidates(server, candidates, MAX_CANDIDATES);
	struct shale_subspace *focused = shale_focused_subspace(server); /* NULL with no monitor */
	struct shale_node *result = NULL;

	switch (sel->ref) {
	case SEL_FOCUSED: {
		result = focused_node(server, candidates, ncand);
		break;
	}
	case SEL_LAST:
		if (focused != NULL) {
			const struct shale_window *now =
			    shale_window_find(&server->model, server->model.now.focus);
			const struct shale_window *last = shale_window_find_before(
			    &server->model, now != NULL ? now->focused : 0);
			result =
			    last != NULL ? shale_placement_window(server, last->id)->node : NULL;
		}
		break;
	case SEL_NEWEST: {
		uint32_t best = 0;
		for (int i = 0; i < ncand; i++) {
			if (!node_matches_filters(candidates[i], sel)) {
				continue;
			}
			if (result == NULL || candidates[i]->id > best) {
				best = candidates[i]->id;
				result = candidates[i];
			}
		}
		return result;
	}
	case SEL_BIGGEST: {
		double best = -1;
		for (int i = 0; i < ncand; i++) {
			if (!node_matches_filters(candidates[i], sel)) {
				continue;
			}
			double area = shale_tree_leaf_area(candidates[i]);
			if (area > best) {
				best = area;
				result = candidates[i];
			}
		}
		return result;
	}
	case SEL_NEXT:
		if (focused == NULL) {
			break;
		}
		result = shale_next_leaf(focused->focus, focused->root);
		if (result == NULL) {
			result = shale_first_extrema(focused->root);
		}
		break;
	case SEL_PREV:
		if (focused == NULL) {
			break;
		}
		result = shale_prev_leaf(focused->focus, focused->root);
		if (result == NULL) {
			result = shale_second_extrema(focused->root);
		}
		break;
	case SEL_DIR:
		result = resolve_direction(server, sel, candidates, ncand);
		break;
	case SEL_NAME: {
		uint32_t id;
		if (!ipc_parse_id(sel->name, 0, &id)) {
			break;
		}
		if (server->ipc.window_ids) {
			result = find_window(server, id);
		} else {
			result = shale_tree_find_node(server, id);
		}
		break;
	}
	}

	if (result != NULL && !node_matches_filters(result, sel)) {
		return NULL;
	}
	return result;
}

/* Round the monitors, without server->nowhere. */
static struct shale_monitor *next_monitor(const struct shale_server *server) {
	struct shale_monitor *m = server->mon != NULL ? server->mon->next : NULL;
	return m != NULL && m != server->nowhere ? m : server->mon_head;
}

static struct shale_monitor *previous_monitor(const struct shale_server *server) {
	struct shale_monitor *m = server->mon != NULL ? server->mon->prev : NULL;
	m = m != NULL ? m : server->mon_tail;
	return m == server->nowhere && m != NULL && m->prev != NULL ? m->prev : m;
}

/* The subspaces of m in a ring, with those that nobody used so far after them: they open on m. */
static struct shale_subspace *next_subspace(struct shale_server *server, struct shale_monitor *m,
					    bool forward) {
	struct shale_subspace *next = shale_subspace_neighbour(server, m->subspace, forward);
	if (next == NULL && !forward && m != server->nowhere) {
		for (struct shale_subspace *d = server->nowhere->subspace_head; d != NULL;
		     d = d->next) {
			next = shale_placement_is_unopened(server, d) ? d : next;
		}
	}
	return next != NULL ? next : forward ? m->subspace_head : m->subspace_tail;
}

struct shale_subspace *ipc_selector_resolve_subspace_ptr(struct shale_server *server,
							 const struct ipc_selector *sel) {
	struct shale_monitor *m = shale_focused_monitor(server);
	switch (sel->ref) {
	case SEL_FOCUSED:
		return shale_focused_subspace(server);
	case SEL_LAST:
		return shale_placement_last_subspace(server);
	case SEL_NEXT:
	case SEL_PREV:
		return m != NULL ? next_subspace(server, m, sel->ref == SEL_NEXT) : NULL;
	case SEL_NAME: {
		/* A subspace name is only globally unique by convention.  Accept
		 * MONITOR/SUBSPACE so duplicate names in per-monitor rings
		 * remain addressable, including relative focused/next/prev
		 * monitors. */
		const char *subspace_name = sel->name;
		/* `0x<id>` reaches a guest subspace that shares its name after an
		 * unplug.  Names stay decimal-safe: only the 0x prefix is an id. */
		if (strncmp(sel->name, "0x", 2) == 0) {
			char *end;
			unsigned long id = strtoul(sel->name, &end, 0);
			for (struct shale_monitor *mon = server->mon_head;
			     mon != NULL && *end == '\0'; mon = mon->next) {
				for (struct shale_subspace *d = mon->subspace_head; d != NULL;
				     d = d->next) {
					if (d->id == id) {
						return d;
					}
				}
			}
		}
		const char *slash = strrchr(sel->name, '/');
		if (slash != NULL) {
			char monitor_name[128];
			size_t len = (size_t)(slash - sel->name);
			if (len == 0 || len >= sizeof(monitor_name) || slash[1] == '\0') {
				return NULL;
			}
			memcpy(monitor_name, sel->name, len);
			monitor_name[len] = '\0';
			subspace_name = slash + 1;
			if (strcmp(monitor_name, "focused") == 0) {
				m = shale_focused_monitor(server);
			} else if (strcmp(monitor_name, "next") == 0) {
				m = next_monitor(server);
			} else if (strcmp(monitor_name, "prev") == 0) {
				m = previous_monitor(server);
			} else if (monitor_name[0] == '^') {
				char *end;
				unsigned long index = strtoul(monitor_name + 1, &end, 10);
				m = server->mon_head;
				if (index == 0 || *end != '\0') {
					m = NULL;
				} else {
					for (unsigned long i = 1; m != NULL && i < index; i++) {
						m = m->next;
					}
					m = m == server->nowhere ? NULL : m;
				}
			} else {
				m = NULL;
				for (struct shale_monitor *candidate = server->mon_head;
				     candidate != NULL; candidate = candidate->next) {
					if (shale_monitor_matches_name(candidate, monitor_name)) {
						m = candidate;
						break;
					}
				}
			}
			if (m == NULL) {
				return NULL;
			}
		} else if (!sel->local && sel->name[0] != '^') {
			m = NULL;
		}

		if (subspace_name[0] == '^') {
			char *end;
			unsigned long index = strtoul(subspace_name + 1, &end, 10);
			if (index == 0 || *end != '\0') {
				return NULL;
			}
			unsigned long i = 1;
			struct shale_subspace *d = NULL;
			if (m != NULL) {
				d = m->subspace_head;
			}
			for (; d != NULL; d = d->next, i++) {
				if (i == index) {
					return d;
				}
			}
			return NULL;
		}
		if (m == NULL) {
			return shale_placement_find(server, subspace_name);
		}
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			if (strcmp(subspace_name, d->name) == 0) {
				return d;
			}
		}
		return NULL;
	}
	default:
		return NULL;
	}
}

struct shale_monitor *ipc_selector_resolve_monitor_ptr(struct shale_server *server,
						       const struct ipc_selector *sel) {
	switch (sel->ref) {
	case SEL_FOCUSED:
		return shale_focused_monitor(server);
	case SEL_LAST:
		return shale_placement_last_monitor(server);
	case SEL_NEXT:
		return next_monitor(server);
	case SEL_PREV:
		return previous_monitor(server);
	case SEL_NAME:
		return shale_monitor_find(server, sel->name);
	case SEL_DIR:
		return shale_monitor_in_direction(server, shale_focused_monitor(server), sel->dir);
	default:
		return NULL;
	}
}

static bool output_matches_name(struct shale_output *output, const char *name) {
	if (output->monitor != NULL && strcmp(output->monitor->name, name) == 0) {
		return true;
	}
	if (output->wlr_output->name != NULL && strcmp(output->wlr_output->name, name) == 0) {
		return true;
	}
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
	return strcmp(identity, name) == 0;
}

struct shale_output *ipc_selector_resolve_output(struct shale_server *server,
						 const struct ipc_selector *sel) {
	if (sel->ref == SEL_NAME) {
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			if (output_matches_name(output, sel->name)) {
				return output;
			}
		}
		wl_list_for_each(output, &server->outputs, link) {
			if (output->monitor == NULL && strcmp(output->name, sel->name) == 0) {
				return output;
			}
		}
		return NULL;
	}
	struct shale_monitor *monitor = ipc_selector_resolve_monitor_ptr(server, sel);
	return monitor != NULL ? monitor->output : NULL;
}
