// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "ipc.h"

#define MAX_CANDIDATES 256

static bool part_matches(struct shale_server *server, struct shale_part part,
			 const struct ipc_selector *sel) {
	const struct shale_toplevel *window = shale_placement_window(server, part.window);
	unsigned int flags = window != NULL ? window->flags : 0;
	for (int i = 0; i < sel->filter_count; i++) {
		bool val;
		switch (sel->filters[i].filt) {
		case FILT_FLOATING:
			val = window != NULL && window->state == NODE_FLOATING;
			break;
		case FILT_TILED:
			val = window == NULL || shale_toplevel_is_tiled(window);
			break;
		case FILT_HIDDEN:
			val = (flags & NODE_FLAG_HIDDEN) != 0;
			break;
		case FILT_URGENT:
			val = (flags & NODE_FLAG_URGENT) != 0;
			break;
		case FILT_LEAF:
			val = part.kind != SHALE_PART_SPLIT;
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

static int gather_candidates(struct shale_server *server, struct shale_part *out, int max) {
	int n = 0;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			shale_for_each_part(part, server, d) {
				if (n < max) {
					out[n++] = part;
				}
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (shale_toplevel_subspace(entry->toplevel) != NULL && n < max) {
			out[n++] = shale_toplevel_part(entry->toplevel);
		}
	}
	return n;
}

static bool part_is_visible(struct shale_server *server, struct shale_part part) {
	const struct shale_toplevel *window = shale_placement_window(server, part.window);
	return window != NULL ? shale_toplevel_drawn(window)
			      : shale_subspace_shown(shale_part_subspace(server, part));
}

static struct shale_part chosen_part(struct shale_server *server) {
	const struct shale_subspace *subspace = shale_focused_subspace(server);
	return shale_core_subspace_find_chosen(&server->model, subspace != NULL ? subspace->id : 0);
}

static struct shale_part focused_part(struct shale_server *server) {
	const struct shale_toplevel *focused = server->focused_toplevel;
	return focused != NULL && shale_toplevel_subspace(focused) != NULL
		   ? shale_toplevel_part(focused)
		   : chosen_part(server);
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

static struct shale_part resolve_direction(struct shale_server *server,
					   const struct ipc_selector *sel,
					   const struct shale_part *candidates,
					   int candidate_count) {
	struct shale_part focus = focused_part(server);
	if (focus.id == 0) {
		return focus;
	}
	struct shale_subspace *focus_subspace = shale_part_subspace(server, focus);
	struct wlr_box from = shale_part_rect(server, focus);
	struct shale_monitor *focus_monitor =
	    focus_subspace != NULL ? focus_subspace->monitor : NULL;
	bool cross_monitor = shale_config_get_bool_for_subspace(server, focus_subspace,
								"navigation.cross_monitor", false);
	int fx = from.x + from.width / 2;
	int fy = from.y + from.height / 2;

	struct shale_part best = {0};
	int best_gap = 0;
	long best_primary = 0;
	long best_secondary = 0;
	for (int i = 0; i < candidate_count; i++) {
		struct shale_part candidate = candidates[i];
		if (candidate.id == focus.id || !part_is_visible(server, candidate) ||
		    !part_matches(server, candidate, sel)) {
			continue;
		}
		struct shale_subspace *candidate_subspace = shale_part_subspace(server, candidate);
		if (sel->local && candidate_subspace != focus_subspace) {
			continue;
		}
		if (!cross_monitor && candidate_subspace != NULL &&
		    candidate_subspace->monitor != focus_monitor) {
			continue;
		}
		struct wlr_box to = shale_part_rect(server, candidate);
		int cx = to.x + to.width / 2;
		int cy = to.y + to.height / 2;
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
		int gap = horizontal ? interval_gap((struct interval){from.y, from.y + from.height},
						    (struct interval){to.y, to.y + to.height})
				     : interval_gap((struct interval){from.x, from.x + from.width},
						    (struct interval){to.x, to.x + to.width});
		bool better = best.id == 0;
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

struct shale_part ipc_find_part(struct shale_server *server, shale_id id) {
	struct shale_part part = shale_part_find(&server->model, id);
	return shale_part_subspace(server, part) != NULL ? part : (struct shale_part){0};
}

/* When it came. A preselected space is no newer than its cell. */
static uint64_t made(const struct shale_model *model, struct shale_part part) {
	return part.window != 0 ? shale_window_find(model, part.window)->opened
				: shale_core_node_find(model, part.node)->made;
}

static struct shale_part find_best(struct shale_server *server, const struct ipc_selector *sel,
				   const struct shale_part *candidates, int count) {
	struct shale_part best = {0};
	double most = -1;
	for (int i = 0; i < count; i++) {
		if (!part_matches(server, candidates[i], sel)) {
			continue;
		}
		struct wlr_box box = shale_part_rect(server, candidates[i]);
		double value = sel->ref == SEL_NEWEST ? (double)made(&server->model, candidates[i])
						      : (double)box.width * box.height;
		if (value > most) {
			most = value;
			best = candidates[i];
		}
	}
	return best;
}

/* The leaf beside the chosen one, round the focused subspace. */
static struct shale_part find_neighbour(struct shale_server *server, bool forward) {
	const struct shale_subspace *d = shale_focused_subspace(server);
	struct shale_part chosen = chosen_part(server), before = {0}, last = {0};
	if (d == NULL) {
		return chosen;
	}
	if (forward) {
		struct shale_part next =
		    shale_core_subspace_next_part(&server->model, d->id, chosen.id);
		return next.id != 0 ? next
				    : shale_core_subspace_next_part(&server->model, d->id, 0);
	}
	shale_for_each_part(part, server, d) {
		if (part.id == chosen.id) {
			before = last;
		}
		last = part;
	}
	return before.id != 0 ? before : last;
}

struct shale_part ipc_selector_resolve_part(struct shale_server *server,
					    const struct ipc_selector *sel) {
	struct shale_part candidates[MAX_CANDIDATES];
	int count = gather_candidates(server, candidates, MAX_CANDIDATES);
	struct shale_part result = {0};

	switch (sel->ref) {
	case SEL_FOCUSED:
		result = focused_part(server);
		break;
	case SEL_LAST:
		if (shale_focused_subspace(server) != NULL) { /* else no monitor is here */
			const struct shale_window *now =
			    shale_window_find(&server->model, server->model.now.focus);
			const struct shale_window *last = shale_window_find_before(
			    &server->model, now != NULL ? now->focused : 0);
			result = shale_part_find(&server->model, last != NULL ? last->id : 0);
		}
		break;
	case SEL_NEWEST:
	case SEL_BIGGEST:
		result = find_best(server, sel, candidates, count);
		break;
	case SEL_NEXT:
	case SEL_PREV:
		result = find_neighbour(server, sel->ref == SEL_NEXT);
		break;
	case SEL_DIR:
		result = resolve_direction(server, sel, candidates, count);
		break;
	case SEL_NAME: {
		uint32_t id;
		if (ipc_parse_id(sel->name, 0, &id)) {
			result = ipc_find_part(server, id);
		}
		break;
	}
	}
	bool matches =
	    result.id != 0 && result.kind != SHALE_PART_SPLIT && part_matches(server, result, sel);
	if (!matches) {
		return (struct shale_part){0};
	}
	for (int i = 0; i < sel->parents; i++) {
		result = shale_part_find_parent(&server->model, result);
	}
	return result;
}

struct shale_part ipc_selector_resolve_node(struct shale_server *server,
					    const struct ipc_selector *sel) {
	struct shale_part part = ipc_selector_resolve_part(server, sel);
	return part.kind != SHALE_PART_SPLIT ? part : (struct shale_part){0};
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
	struct shale_subspace *next =
	    shale_subspace_neighbour(server, shale_monitor_subspace(m), forward);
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
	if (sel->parents > 0) {
		return NULL; /* only a node has one */
	}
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
	if (sel->parents > 0) {
		return NULL; /* only a node has one */
	}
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
	if (sel->ref == SEL_NAME && sel->parents == 0) {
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

struct shale_subspace *shale_ipc_find_subspace(struct shale_server *server, const char *selector) {
	struct ipc_selector sel;
	char err[256];
	struct shale_subspace *named = shale_placement_find(server, selector);
	if (named != NULL || !ipc_parse_selector(selector, &sel, err, sizeof(err))) {
		return named;
	}
	return ipc_selector_resolve_subspace_ptr(server, &sel);
}

struct shale_monitor *shale_ipc_find_monitor(struct shale_server *server, const char *selector) {
	struct ipc_selector sel;
	char err[256];
	struct shale_monitor *named = shale_monitor_find(server, selector);
	if (named != NULL || !ipc_parse_selector(selector, &sel, err, sizeof(err))) {
		return named;
	}
	return ipc_selector_resolve_monitor_ptr(server, &sel);
}
