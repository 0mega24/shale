// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "ipc.h"

#define MAX_CANDIDATES 256

static bool part_matches(struct shale_server *server, struct shale_node_ref part,
			 const struct ipc_selector *sel) {
	const struct shale_toplevel *window = shale_placement_window(server, part.window);
	unsigned int flags = window != NULL ? shale_toplevel_flags(window) : 0;
	for (int i = 0; i < sel->filter_count; i++) {
		bool val;
		switch (sel->filters[i].filt) {
		case FILT_FLOATING:
			val = window != NULL && shale_toplevel_is_floating(window);
			break;
		case FILT_TILED:
			val = window == NULL || shale_toplevel_is_tiled(window);
			break;
		case FILT_MINIMIZED:
			val = (flags & SHALE_WINDOW_FLAG_MINIMIZED) != 0;
			break;
		case FILT_URGENT:
			val = (flags & SHALE_WINDOW_FLAG_URGENT) != 0;
			break;
		case FILT_CELL:
			val = part.kind != SHALE_NODE_REF_SPLIT;
			break;
		case FILT_WINDOW:
			val = window != NULL;
			break;
		case FILT_STICKY:
			val = (flags & SHALE_WINDOW_FLAG_STICKY) != 0;
			break;
		case FILT_PROTECTED:
			val = (flags & SHALE_WINDOW_FLAG_PROTECTED) != 0;
			break;
		case FILT_MARKED:
			val = (flags & SHALE_WINDOW_FLAG_MARKED) != 0;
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

static int gather_candidates(struct shale_server *server, struct shale_node_ref *out, int max) {
	int n = 0;
	shale_for_each_monitor(m, server) {
		shale_for_each_subspace(d, server, m) {
			shale_for_each_part(part, server, d) {
				if (n < max) {
					out[n++] = part;
				}
			}
		}
	}
	const struct shale_toplevel *window;
	wl_list_for_each(window, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_subspace(window) != 0 && !shale_toplevel_is_tiled(window) &&
		    n < max) {
			out[n++] = shale_toplevel_part(window);
		}
	}
	return n;
}

/* A window on a canvas. */
static bool is_on_canvas(const struct shale_server *server, struct shale_node_ref part) {
	const struct shale_toplevel *window = shale_placement_window(server, part.window);
	return window != NULL && shale_toplevel_is_tiled(window) &&
	       shale_subspace_is_canvas(server, shale_toplevel_subspace(window));
}

/* It can lie out of view, in a row of columns or on a canvas. */
static bool is_in_layout(const struct shale_server *server, struct shale_node_ref part) {
	return shale_node_column(&server->model, part.id) != 0 || is_on_canvas(server, part);
}

/* What of a part shows: the edge of its subspace cuts it. False: nothing. */
static bool find_shown_box(struct shale_server *server, struct shale_node_ref part,
			   struct shale_box *shown) {
	const struct shale_toplevel *window = shale_placement_window(server, part.window);
	shale_id d = shale_node_ref_subspace(server, part);
	struct wlr_box box = shale_node_ref_rect(server, part);
	bool shows =
	    window != NULL ? shale_toplevel_drawn(window) : shale_subspace_shown(server, d);
	if (is_in_layout(server, part)) {
		const struct wlr_box area =
		    shale_columns_view(server, d, shale_node_ref_monitor(server, part));
		shows = shows && wlr_box_intersection(&box, &box, &area);
	}
	*shown = (struct shale_box){box.x, box.y, box.width, box.height};
	return shows;
}

static struct shale_node_ref chosen_part(struct shale_server *server) {
	return shale_subspace_find_chosen(&server->model, shale_focused_subspace(server));
}

static struct shale_node_ref focused_part(struct shale_server *server) {
	const struct shale_toplevel *focused = server->focused_toplevel;
	return focused != NULL && shale_toplevel_subspace(focused) != 0
		   ? shale_toplevel_part(focused)
		   : chosen_part(server);
}

static struct shale_box part_box(struct shale_server *server, struct shale_node_ref part) {
	struct wlr_box box = shale_node_ref_rect(server, part);
	return (struct shale_box){box.x, box.y, box.width, box.height};
}

/* In a row of columns or on a canvas: a part on that side, in view or not. In a row north and south
 * stay in the column. */
static struct shale_node_ref find_in_layout(struct shale_server *server,
					    const struct ipc_selector *sel,
					    struct shale_node_ref focus,
					    const struct shale_node_ref *candidates,
					    int candidate_count) {
	const struct shale_model *model = &server->model;
	shale_id own = shale_node_column(model, focus.id);
	const struct shale_box from = part_box(server, focus);
	struct shale_node_ref best = {0};
	struct shale_box best_box = {0};
	const bool canvas = is_on_canvas(server, focus);
	for (int i = 0; i < candidate_count && (own != 0 || canvas); i++) {
		struct shale_node_ref candidate = candidates[i];
		shale_id column = shale_node_column(model, candidate.id);
		if (candidate.id == focus.id || !is_in_layout(server, candidate) ||
		    !shale_subspace_shares_row(model, shale_node_ref_subspace(server, candidate),
					       shale_node_ref_subspace(server, focus)) ||
		    ((sel->dir == SHALE_NORTH || sel->dir == SHALE_SOUTH) && column != own) ||
		    !part_matches(server, candidate, sel)) {
			continue;
		}
		struct shale_box to = part_box(server, candidate);
		if (shale_box_is_toward(from, sel->dir, to) &&
		    (best.id == 0 || shale_box_is_nearer(from, sel->dir, to, best_box))) {
			best = candidate;
			best_box = to;
		}
	}
	return best;
}

static struct shale_node_ref resolve_direction(struct shale_server *server,
					       const struct ipc_selector *sel,
					       const struct shale_node_ref *candidates,
					       int candidate_count) {
	struct shale_node_ref focus = focused_part(server);
	if (focus.id == 0) {
		return focus;
	}
	shale_id focus_subspace = shale_node_ref_subspace(server, focus);
	struct shale_node_ref best =
	    find_in_layout(server, sel, focus, candidates, candidate_count);
	if (best.id != 0) {
		return best;
	}
	bool in_layout = is_in_layout(server, focus);
	struct shale_box from;
	if (!find_shown_box(server, focus, &from)) {
		from = part_box(server, focus);
	}
	shale_id focus_monitor = focus_subspace != 0 ? shale_node_ref_monitor(server, focus) : 0;
	bool cross_monitor = shale_config_get_bool_for_subspace(server, focus_subspace,
								"navigation.cross_monitor", false);

	struct shale_box best_box = {0}, to;
	for (int i = 0; i < candidate_count; i++) {
		struct shale_node_ref candidate = candidates[i];
		if (candidate.id == focus.id || !find_shown_box(server, candidate, &to) ||
		    !part_matches(server, candidate, sel)) {
			continue;
		}
		shale_id candidate_subspace = shale_node_ref_subspace(server, candidate);
		bool same_row =
		    shale_subspace_shares_row(&server->model, candidate_subspace, focus_subspace);
		if (sel->local && !same_row) {
			continue;
		}
		if (in_layout && same_row && is_in_layout(server, candidate)) {
			continue;
		}
		if (!cross_monitor && candidate_subspace != 0 &&
		    !shale_subspace_spans_to(&server->model, focus_subspace, candidate_subspace) &&
		    shale_node_ref_monitor(server, candidate) != focus_monitor) {
			continue;
		}
		if (shale_box_is_toward(from, sel->dir, to) &&
		    (best.id == 0 || shale_box_is_nearer(from, sel->dir, to, best_box))) {
			best = candidate;
			best_box = to;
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

struct shale_node_ref ipc_find_part(struct shale_server *server, shale_id id) {
	struct shale_node_ref part = shale_node_ref_find(&server->model, id);
	return shale_node_ref_subspace(server, part) != 0 ? part : (struct shale_node_ref){0};
}

/* When it came. A preselected space is no newer than its cell. */
static uint64_t made(const struct shale_model *model, struct shale_node_ref part) {
	return part.window != 0 ? shale_window_find(model, part.window)->opened
				: shale_node_find(model, part.node)->made;
}

static struct shale_node_ref find_best(struct shale_server *server, const struct ipc_selector *sel,
				       const struct shale_node_ref *candidates, int count) {
	struct shale_node_ref best = {0};
	double most = -1;
	for (int i = 0; i < count; i++) {
		if (!part_matches(server, candidates[i], sel)) {
			continue;
		}
		struct wlr_box box = shale_node_ref_rect(server, candidates[i]);
		double value = sel->ref == SEL_NEWEST ? (double)made(&server->model, candidates[i])
						      : (double)box.width * box.height;
		if (value > most) {
			most = value;
			best = candidates[i];
		}
	}
	return best;
}

/* The cell beside the chosen one, round the focused subspace. */
static struct shale_node_ref find_neighbour(struct shale_server *server, bool forward) {
	shale_id d = shale_focused_subspace(server);
	struct shale_node_ref chosen = chosen_part(server), before = {0}, last = {0};
	if (d == 0) {
		return chosen;
	}
	if (forward) {
		struct shale_node_ref next = shale_subspace_next_part(&server->model, d, chosen.id);
		return next.id != 0 ? next : shale_subspace_next_part(&server->model, d, 0);
	}
	shale_for_each_part(part, server, d) {
		if (part.id == chosen.id) {
			before = last;
		}
		last = part;
	}
	return before.id != 0 ? before : last;
}

struct shale_node_ref ipc_selector_resolve_part(struct shale_server *server,
						const struct ipc_selector *sel) {
	struct shale_node_ref candidates[MAX_CANDIDATES];
	int count = gather_candidates(server, candidates, MAX_CANDIDATES);
	struct shale_node_ref result = {0};

	switch (sel->ref) {
	case SEL_FOCUSED:
		result = focused_part(server);
		break;
	case SEL_LAST:
		if (shale_focused_subspace(server) != 0) { /* else no monitor is here */
			const struct shale_window *now =
			    shale_window_find(&server->model, server->model.now.focus);
			const struct shale_window *last = shale_window_find_before(
			    &server->model, now != NULL ? now->focused : 0);
			result = shale_node_ref_find(&server->model, last != NULL ? last->id : 0);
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
	bool matches = result.id != 0 && result.kind != SHALE_NODE_REF_SPLIT &&
		       part_matches(server, result, sel);
	if (!matches) {
		return (struct shale_node_ref){0};
	}
	for (int i = 0; i < sel->parents; i++) {
		result = shale_node_ref_find_parent(&server->model, result);
	}
	return result;
}

struct shale_node_ref ipc_selector_resolve_node(struct shale_server *server,
						const struct ipc_selector *sel) {
	struct shale_node_ref part = ipc_selector_resolve_part(server, sel);
	return part.kind != SHALE_NODE_REF_SPLIT ? part : (struct shale_node_ref){0};
}

/* Round the monitors. */
static shale_id other_monitor(struct shale_server *server, bool forward) {
	shale_id m = shale_monitor_next_placed(server, server->focused_monitor, forward);
	return m != 0 ? m : shale_monitor_next_placed(server, 0, forward);
}

/* The subspaces of m in a ring, with those that nobody used so far after them: they open on m. */
static shale_id next_subspace(struct shale_server *server, shale_id m, bool forward) {
	shale_id next =
	    shale_subspace_neighbour(server, shale_monitor_subspace(server, m), forward);
	if (next == 0 && !forward) {
		shale_for_each_subspace(d, server, 0) {
			next = shale_placement_is_unopened(server, d) ? d : next;
		}
	}
	return next != 0 ? next : shale_subspace_next(server, m, 0, forward);
}

shale_id ipc_selector_resolve_subspace(struct shale_server *server,
				       const struct ipc_selector *sel) {
	if (sel->parents > 0) {
		return 0; /* only a node has one */
	}
	shale_id m = shale_focused_monitor(server);
	switch (sel->ref) {
	case SEL_FOCUSED:
		return shale_focused_subspace(server);
	case SEL_LAST:
		return shale_placement_last_subspace(server);
	case SEL_NEXT:
	case SEL_PREV:
		return m != 0 ? next_subspace(server, m, sel->ref == SEL_NEXT) : 0;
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
			if (*end == '\0' && id <= UINT32_MAX &&
			    shale_subspace_find(&server->model, (shale_id)id) != NULL) {
				return (shale_id)id;
			}
		}
		const char *slash = strrchr(sel->name, '/');
		if (slash != NULL) {
			char monitor_name[128];
			size_t len = (size_t)(slash - sel->name);
			if (len == 0 || len >= sizeof(monitor_name) || slash[1] == '\0') {
				return 0;
			}
			memcpy(monitor_name, sel->name, len);
			monitor_name[len] = '\0';
			subspace_name = slash + 1;
			if (strcmp(monitor_name, "focused") == 0) {
				m = shale_focused_monitor(server);
			} else if (strcmp(monitor_name, "next") == 0) {
				m = other_monitor(server, true);
			} else if (strcmp(monitor_name, "prev") == 0) {
				m = other_monitor(server, false);
			} else if (monitor_name[0] == '^') {
				char *end;
				unsigned long index = strtoul(monitor_name + 1, &end, 10);
				m = 0;
				for (unsigned long i = 0; *end == '\0' && i < index; i++) {
					m = shale_monitor_next_placed(server, m, true);
					if (m == 0) {
						return 0;
					}
				}
			} else {
				m = 0;
				shale_for_each_monitor(candidate, server) {
					if (shale_monitor_matches_name(server, candidate,
								       monitor_name)) {
						m = candidate;
						break;
					}
				}
			}
			if (m == 0) {
				return 0;
			}
		} else if (!sel->local && sel->name[0] != '^') {
			m = 0;
		}

		if (subspace_name[0] == '^') {
			char *end;
			unsigned long index = strtoul(subspace_name + 1, &end, 10);
			if (index == 0 || *end != '\0') {
				return 0;
			}
			shale_id d = 0;
			for (unsigned long i = 0; m != 0 && i < index; i++) {
				d = shale_subspace_next(server, m, d, true);
				if (d == 0) {
					break;
				}
			}
			return d;
		}
		if (m == 0) {
			return shale_placement_find(server, subspace_name);
		}
		shale_for_each_subspace(d, server, m) {
			if (strcmp(subspace_name, shale_subspace_name(server, d)) == 0) {
				return d;
			}
		}
		return 0;
	}
	default:
		return 0;
	}
}

shale_id ipc_selector_resolve_monitor(struct shale_server *server, const struct ipc_selector *sel) {
	if (sel->parents > 0) {
		return 0; /* only a node has one */
	}
	switch (sel->ref) {
	case SEL_FOCUSED:
		return shale_focused_monitor(server);
	case SEL_LAST:
		return shale_placement_last_monitor(server);
	case SEL_NEXT:
		return other_monitor(server, true);
	case SEL_PREV:
		return other_monitor(server, false);
	case SEL_NAME:
		return shale_monitor_by_name(server, sel->name);
	case SEL_DIR:
		return shale_monitor_find_toward(&server->model, shale_focused_monitor(server),
						 sel->dir);
	default:
		return 0;
	}
}

static bool output_matches_name(struct shale_output *output, const char *name) {
	if (output->monitor != 0 &&
	    strcmp(shale_monitor_label(output->server, output->monitor), name) == 0) {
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
			if (output->monitor == 0 && strcmp(output->name, sel->name) == 0) {
				return output;
			}
		}
		return NULL;
	}
	return shale_monitor_output(server, ipc_selector_resolve_monitor(server, sel));
}

shale_id shale_ipc_find_subspace(struct shale_server *server, const char *selector) {
	struct ipc_selector sel;
	char err[256];
	shale_id named = shale_placement_find(server, selector);
	if (named != 0 || !ipc_parse_selector(selector, &sel, err, sizeof(err))) {
		return named;
	}
	return ipc_selector_resolve_subspace(server, &sel);
}

shale_id shale_ipc_find_monitor(struct shale_server *server, const char *selector) {
	struct ipc_selector sel;
	char err[256];
	shale_id named = shale_monitor_by_name(server, selector);
	if (named != 0 || !ipc_parse_selector(selector, &sel, err, sizeof(err))) {
		return named;
	}
	return ipc_selector_resolve_monitor(server, &sel);
}
