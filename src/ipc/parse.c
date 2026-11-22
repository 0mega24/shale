#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"

/* Pixel arguments are cast to int; this bound keeps the cast defined. */
#define PIXEL_ARG_MAX 1000000.0

/* A finite number in [min, max] with no trailing text; isfinite() also rejects nan. */
static bool parse_double(const char *flag, const char *text, double min, double max, double *out,
			 char *err, size_t errlen) {
	char *end = NULL;
	double v = strtod(text, &end);
	if (end == text || *end != '\0' || !isfinite(v) || v < min || v > max) {
		snprintf(err, errlen, "%s requires a number from %g to %g, got '%s'", flag, min,
			 max, text);
		return false;
	}
	*out = v;
	return true;
}

static bool flag_is(const char *a, const char *shortf, const char *longf) {
	return strcmp(a, shortf) == 0 || strcmp(a, longf) == 0;
}

static bool dir_word(const char *w, int *out) {
	static const struct {
		const char *name;
		enum shale_dir dir;
	} dirs[] = {
	    {"west", DIR_WEST}, {"east", DIR_EAST}, {"north", DIR_NORTH}, {"south", DIR_SOUTH}};
	for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
		if (strcmp(w, dirs[i].name) == 0) {
			*out = dirs[i].dir;
			return true;
		}
	}
	return false;
}

static bool is_filter_word(const char *w) {
	const char *s = w;
	if (w[0] == '~' || w[0] == '!') {
		s = w + 1;
	}
	return strcmp(s, "floating") == 0 || strcmp(s, "tiled") == 0 || strcmp(s, "hidden") == 0 ||
	       strcmp(s, "urgent") == 0 || strcmp(s, "leaf") == 0 || strcmp(s, "window") == 0 ||
	       strcmp(s, "sticky") == 0 || strcmp(s, "private") == 0 || strcmp(s, "locked") == 0 ||
	       strcmp(s, "marked") == 0 || strcmp(s, "scratch") == 0;
}

static bool is_event_type_word(const char *w) {
	return strcmp(w, "monitor_connect") == 0 || strcmp(w, "monitor_disconnect") == 0 ||
	       strcmp(w, "monitor_focus") == 0 || strcmp(w, "monitor_primary") == 0 ||
	       strcmp(w, "desktop_focus") == 0 || strcmp(w, "desktop_layout") == 0 ||
	       strcmp(w, "node_add") == 0 || strcmp(w, "node_remove") == 0 ||
	       strcmp(w, "node_swap") == 0 || strcmp(w, "node_transfer") == 0 ||
	       strcmp(w, "node_focus") == 0 || strcmp(w, "node_activate") == 0 ||
	       strcmp(w, "node_presel") == 0 || strcmp(w, "node_stack") == 0 ||
	       strcmp(w, "node_geometry") == 0 || strcmp(w, "node_state") == 0 ||
	       strcmp(w, "node_flag") == 0 || strcmp(w, "pointer_action") == 0 ||
	       strcmp(w, "report") == 0 || strcmp(w, "config_reload_error") == 0 ||
	       strcmp(w, "idle_state") == 0 || strcmp(w, "role_park") == 0 ||
	       strcmp(w, "role_collapse") == 0 || strcmp(w, "role_move_to_fallback") == 0 ||
	       strcmp(w, "role_restore") == 0;
}

static bool parse_selector(const char *tok, struct ipc_selector *sel, char *err, size_t errlen) {
	memset(sel, 0, sizeof(*sel));
	sel->present = true;

	char buf[256];
	snprintf(buf, sizeof(buf), "%s", tok);

	char *segs[1 + IPC_MAX_FILTERS + 2];
	int nseg = 0;
	char *save = NULL;
	for (char *s = strtok_r(buf, ".", &save);
	     s != NULL && nseg < (int)(sizeof(segs) / sizeof(segs[0]));
	     s = strtok_r(NULL, ".", &save)) {
		segs[nseg++] = s;
	}
	if (nseg == 0) {
		snprintf(err, errlen, "empty selector");
		return false;
	}

	int start = 1;
	const char *base = segs[0];
	if (is_filter_word(base)) {
		sel->ref = SEL_FOCUSED;
		start = 0;
	} else if (strcmp(base, "focused") == 0) {
		sel->ref = SEL_FOCUSED;
	} else if (strcmp(base, "last") == 0) {
		sel->ref = SEL_LAST;
	} else if (strcmp(base, "newest") == 0) {
		sel->ref = SEL_NEWEST;
	} else if (strcmp(base, "biggest") == 0) {
		sel->ref = SEL_BIGGEST;
	} else if (strcmp(base, "next") == 0) {
		sel->ref = SEL_NEXT;
	} else if (strcmp(base, "prev") == 0) {
		sel->ref = SEL_PREV;
	} else if (strcmp(base, "west") == 0) {
		sel->ref = SEL_DIR;
		sel->dir = DIR_WEST;
	} else if (strcmp(base, "east") == 0) {
		sel->ref = SEL_DIR;
		sel->dir = DIR_EAST;
	} else if (strcmp(base, "north") == 0) {
		sel->ref = SEL_DIR;
		sel->dir = DIR_NORTH;
	} else if (strcmp(base, "south") == 0) {
		sel->ref = SEL_DIR;
		sel->dir = DIR_SOUTH;
	} else {
		sel->ref = SEL_NAME;
		snprintf(sel->name, sizeof(sel->name), "%s", base);
	}

	for (int i = start; i < nseg; i++) {
		const char *seg = segs[i];
		if (strcmp(seg, "local") == 0) {
			sel->local = true;
			continue;
		}
		if (!is_filter_word(seg)) {
			snprintf(err, errlen, "unknown selector modifier '%s'", seg);
			return false;
		}
		if (sel->filter_count >= IPC_MAX_FILTERS) {
			snprintf(err, errlen, "too many selector filters");
			return false;
		}
		bool neg = seg[0] == '~' || seg[0] == '!';
		const char *name = seg;
		if (neg) {
			name = seg + 1;
		}
		struct ipc_filter *f = &sel->filters[sel->filter_count++];
		f->negate = neg;
		if (strcmp(name, "floating") == 0) {
			f->filt = FILT_FLOATING;
		} else if (strcmp(name, "tiled") == 0) {
			f->filt = FILT_TILED;
		} else if (strcmp(name, "hidden") == 0) {
			f->filt = FILT_HIDDEN;
		} else if (strcmp(name, "urgent") == 0) {
			f->filt = FILT_URGENT;
		} else if (strcmp(name, "leaf") == 0) {
			f->filt = FILT_LEAF;
		} else if (strcmp(name, "window") == 0) {
			f->filt = FILT_WINDOW;
		} else if (strcmp(name, "sticky") == 0) {
			f->filt = FILT_STICKY;
		} else if (strcmp(name, "private") == 0) {
			f->filt = FILT_PRIVATE;
		} else if (strcmp(name, "locked") == 0) {
			f->filt = FILT_LOCKED;
		} else if (strcmp(name, "marked") == 0) {
			f->filt = FILT_MARKED;
		} else if (strcmp(name, "scratch") == 0) {
			f->filt = FILT_SCRATCH;
		}
	}
	return true;
}

static bool parse_node(int argc, char **argv, struct ipc_node_command *out, char *err,
		       size_t errlen) {
	memset(out, 0, sizeof(*out));
	int i = 0;
	if (i < argc && argv[i][0] != '-') {
		if (!parse_selector(argv[i], &out->target, err, errlen)) {
			return false;
		}
		i++;
	} else {
		out->target.ref = SEL_FOCUSED;
	}

	while (i < argc) {
		const char *a = argv[i];
		if (out->action_count >= IPC_MAX_ACTIONS) {
			snprintf(err, errlen, "too many node actions");
			return false;
		}
		struct ipc_node_action *act = &out->actions[out->action_count];
		memset(act, 0, sizeof(*act));

		if (flag_is(a, "-f", "--focus")) {
			act->kind = NACT_FOCUS;
			i++;
			if (i < argc && argv[i][0] != '-') {
				if (!parse_selector(argv[i], &act->sel, err, errlen)) {
					return false;
				}
				i++;
			} else {
				act->sel = out->target;
			}
		} else if (flag_is(a, "-a", "--activate")) {
			act->kind = NACT_ACTIVATE;
			i++;
			if (i < argc && argv[i][0] != '-') {
				if (!parse_selector(argv[i], &act->sel, err, errlen)) {
					return false;
				}
				i++;
			} else {
				act->sel = out->target;
			}
		} else if (flag_is(a, "-d", "--to-desktop")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-d requires a desktop selector");
				return false;
			}
			act->kind = NACT_TO_DESKTOP;
			if (!parse_selector(argv[i], &act->sel, err, errlen)) {
				return false;
			}
			i++;
		} else if (flag_is(a, "-m", "--to-monitor")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-m requires a monitor selector");
				return false;
			}
			act->kind = NACT_TO_MONITOR;
			if (!parse_selector(argv[i], &act->sel, err, errlen)) {
				return false;
			}
			i++;
		} else if (flag_is(a, "-n", "--to-node")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-n requires a selector");
				return false;
			}
			act->kind = NACT_TO_NODE;
			if (!parse_selector(argv[i], &act->sel, err, errlen)) {
				return false;
			}
			i++;
		} else if (flag_is(a, "-s", "--swap")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-s requires a selector");
				return false;
			}
			act->kind = NACT_SWAP;
			if (!parse_selector(argv[i], &act->sel, err, errlen)) {
				return false;
			}
			i++;
		} else if (flag_is(a, "-g", "--flag")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-g requires FLAG[=on|off|toggle]");
				return false;
			}
			act->kind = NACT_FLAG;
			const char *v = argv[i];
			const char *eq = strchr(v, '=');
			if (eq != NULL) {
				size_t namelen = (size_t)(eq - v);
				if (namelen >= sizeof(act->str)) {
					namelen = sizeof(act->str) - 1;
				}
				memcpy(act->str, v, namelen);
				act->str[namelen] = '\0';
				const char *val = eq + 1;
				if (strcmp(val, "on") == 0) {
					act->ivalue = 1;
				} else if (strcmp(val, "off") == 0) {
					act->ivalue = 0;
				} else if (strcmp(val, "toggle") == 0) {
					act->ivalue = 2;
				} else {
					snprintf(err, errlen, "invalid flag value '%s'", val);
					return false;
				}
			} else {
				snprintf(act->str, sizeof(act->str), "%s", v);
				act->ivalue = 2;
			}
			if (strcmp(act->str, "hidden") != 0 && strcmp(act->str, "sticky") != 0 &&
			    strcmp(act->str, "private") != 0 && strcmp(act->str, "locked") != 0 &&
			    strcmp(act->str, "marked") != 0 && strcmp(act->str, "urgent") != 0) {
				snprintf(err, errlen, "unknown node flag '%s'", act->str);
				return false;
			}
			i++;
		} else if (flag_is(a, "-l", "--layer")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-l requires below|normal|above");
				return false;
			}
			act->kind = NACT_LAYER;
			if (strcmp(argv[i], "below") == 0) {
				act->ivalue = LAYER_BELOW;
			} else if (strcmp(argv[i], "normal") == 0) {
				act->ivalue = LAYER_NORMAL;
			} else if (strcmp(argv[i], "above") == 0) {
				act->ivalue = LAYER_ABOVE;
			} else {
				snprintf(err, errlen, "invalid layer '%s'", argv[i]);
				return false;
			}
			i++;
		} else if (flag_is(a, "-t", "--state")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-t requires a state");
				return false;
			}
			act->kind = NACT_STATE;
			if (strcmp(argv[i], "tiled") == 0) {
				act->ivalue = NODE_TILED;
			} else if (strcmp(argv[i], "pseudo_tiled") == 0) {
				act->ivalue = NODE_PSEUDO_TILED;
			} else if (strcmp(argv[i], "floating") == 0) {
				act->ivalue = NODE_FLOATING;
			} else if (strcmp(argv[i], "fullscreen") == 0) {
				act->ivalue = NODE_FULLSCREEN;
			} else {
				snprintf(err, errlen, "invalid state '%s'", argv[i]);
				return false;
			}
			i++;
		} else if (flag_is(a, "-p", "--presel-dir")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-p requires [~]DIR");
				return false;
			}
			act->kind = NACT_PRESEL_DIR;
			const char *v = argv[i];
			if (v[0] == '~') {
				act->ivalue = 1;
				v++;
			} else {
				act->ivalue = 0;
			}
			if (strcmp(v, "west") == 0) {
				act->d1 = DIR_WEST;
			} else if (strcmp(v, "east") == 0) {
				act->d1 = DIR_EAST;
			} else if (strcmp(v, "north") == 0) {
				act->d1 = DIR_NORTH;
			} else if (strcmp(v, "south") == 0) {
				act->d1 = DIR_SOUTH;
			} else {
				snprintf(err, errlen, "invalid presel direction '%s'", v);
				return false;
			}
			i++;
		} else if (flag_is(a, "-o", "--presel-ratio")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-o requires a ratio");
				return false;
			}
			act->kind = NACT_PRESEL_RATIO;
			if (!parse_double("-o", argv[i], 0.0, 1.0, &act->d1, err, errlen)) {
				return false;
			}
			i++;
		} else if (flag_is(a, "-r", "--ratio")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-r requires a ratio");
				return false;
			}
			act->kind = NACT_RATIO;
			if (!parse_double("-r", argv[i], 0.0, 1.0, &act->d1, err, errlen)) {
				return false;
			}
			i++;
		} else if (flag_is(a, "-v", "--move")) {
			i++;
			if (i < argc && dir_word(argv[i], &act->ivalue)) {
				act->kind = NACT_MOVE_DIR;
				i++;
			} else if (i + 1 >= argc) {
				snprintf(err, errlen,
					 "-v requires DX DY or west|east|"
					 "north|south");
				return false;
			} else {
				act->kind = NACT_MOVE;
				if (!parse_double("-v", argv[i], -PIXEL_ARG_MAX, PIXEL_ARG_MAX,
						  &act->d1, err, errlen) ||
				    !parse_double("-v", argv[i + 1], -PIXEL_ARG_MAX, PIXEL_ARG_MAX,
						  &act->d2, err, errlen)) {
					return false;
				}
				i += 2;
			}
		} else if (strcmp(a, "--chord") == 0) {
			i++;
			act->kind = NACT_CHORD;
			act->ivalue = -1;
			if (i < argc && dir_word(argv[i], &act->ivalue)) {
				i++;
			}
		} else if (flag_is(a, "-D", "--drop")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen,
					 "-D requires SEL [north|south|east|"
					 "west|center]");
				return false;
			}
			act->kind = NACT_DROP;
			if (!parse_selector(argv[i], &act->sel, err, errlen)) {
				return false;
			}
			i++;
			act->ivalue = SHALE_DROP_CENTER;
			if (i < argc && argv[i][0] != '-') {
				if (strcmp(argv[i], "center") == 0) {
					act->ivalue = SHALE_DROP_CENTER;
				} else if (strcmp(argv[i], "north") == 0) {
					act->ivalue = SHALE_DROP_NORTH;
				} else if (strcmp(argv[i], "south") == 0) {
					act->ivalue = SHALE_DROP_SOUTH;
				} else if (strcmp(argv[i], "east") == 0) {
					act->ivalue = SHALE_DROP_EAST;
				} else if (strcmp(argv[i], "west") == 0) {
					act->ivalue = SHALE_DROP_WEST;
				} else {
					snprintf(err, errlen, "invalid drop zone '%s'", argv[i]);
					return false;
				}
				i++;
			}
		} else if (flag_is(a, "-z", "--resize")) {
			i++;
			if (i + 2 >= argc) {
				snprintf(err, errlen, "-z requires SIDE DX DY");
				return false;
			}
			act->kind = NACT_RESIZE;
			snprintf(act->str, sizeof(act->str), "%s", argv[i]);
			if (strcmp(act->str, "left") != 0 && strcmp(act->str, "right") != 0 &&
			    strcmp(act->str, "top") != 0 && strcmp(act->str, "bottom") != 0) {
				snprintf(err, errlen, "invalid resize side '%s'", act->str);
				return false;
			}
			if (!parse_double("-z", argv[i + 1], -PIXEL_ARG_MAX, PIXEL_ARG_MAX,
					  &act->d1, err, errlen) ||
			    !parse_double("-z", argv[i + 2], -PIXEL_ARG_MAX, PIXEL_ARG_MAX,
					  &act->d2, err, errlen)) {
				return false;
			}
			i += 3;
		} else if (flag_is(a, "-F", "--flip")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-F requires horizontal|vertical");
				return false;
			}
			act->kind = NACT_FLIP;
			if (strcmp(argv[i], "horizontal") == 0) {
				act->ivalue = FLIP_HORIZONTAL;
			} else if (strcmp(argv[i], "vertical") == 0) {
				act->ivalue = FLIP_VERTICAL;
			} else {
				snprintf(err, errlen, "invalid flip '%s'", argv[i]);
				return false;
			}
			i++;
		} else if (flag_is(a, "-E", "--equalize")) {
			act->kind = NACT_EQUALIZE;
			i++;
		} else if (flag_is(a, "-B", "--balance")) {
			act->kind = NACT_BALANCE;
			i++;
		} else if (flag_is(a, "-C", "--circulate")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-C requires forward|backward");
				return false;
			}
			act->kind = NACT_CIRCULATE;
			if (strcmp(argv[i], "forward") == 0) {
				act->ivalue = CIRCULATE_FORWARD;
			} else if (strcmp(argv[i], "backward") == 0) {
				act->ivalue = CIRCULATE_BACKWARD;
			} else {
				snprintf(err, errlen, "invalid circulate direction '%s'", argv[i]);
				return false;
			}
			i++;
		} else if (flag_is(a, "-c", "--close")) {
			act->kind = NACT_CLOSE;
			i++;
		} else if (flag_is(a, "-k", "--kill")) {
			act->kind = NACT_KILL;
			i++;
		} else if (flag_is(a, "-i", "--insert-receptacle")) {
			act->kind = NACT_INSERT_RECEPTACLE;
			i++;
		} else if (strcmp(a, "--split") == 0) {
			i++;
			if (i + 1 >= argc) {
				snprintf(err, errlen, "--split requires DIR COUNT");
				return false;
			}
			act->kind = NACT_SPLIT;
			if (strcmp(argv[i], "west") == 0) {
				act->ivalue = DIR_WEST;
			} else if (strcmp(argv[i], "east") == 0) {
				act->ivalue = DIR_EAST;
			} else if (strcmp(argv[i], "north") == 0) {
				act->ivalue = DIR_NORTH;
			} else if (strcmp(argv[i], "south") == 0) {
				act->ivalue = DIR_SOUTH;
			} else {
				snprintf(err, errlen, "invalid split direction '%s'", argv[i]);
				return false;
			}
			char *end = NULL;
			long count = strtol(argv[i + 1], &end, 10);
			if (*argv[i + 1] == '\0' || *end != '\0') {
				snprintf(err, errlen, "--split count must be an integer");
				return false;
			}
			if (count < 2) {
				snprintf(err, errlen, "--split count must be at least 2");
				return false;
			}
			if (count > 256) {
				snprintf(err, errlen, "--split count must be at most 256");
				return false;
			}
			act->d1 = (double)count;
			i += 2;
		} else {
			snprintf(err, errlen, "unknown node flag '%s'", a);
			return false;
		}
		out->action_count++;
	}
	return true;
}

static bool parse_desktop(int argc, char **argv, struct ipc_desktop_command *out, char *err,
			  size_t errlen) {
	memset(out, 0, sizeof(*out));
	int i = 0;
	if (i < argc && argv[i][0] != '-') {
		if (!parse_selector(argv[i], &out->target, err, errlen)) {
			return false;
		}
		i++;
	} else {
		out->target.ref = SEL_FOCUSED;
	}

	while (i < argc) {
		const char *a = argv[i];
		if (out->action_count >= 8) {
			snprintf(err, errlen, "too many desktop actions");
			return false;
		}
		struct ipc_desktop_action *act = &out->actions[out->action_count];
		memset(act, 0, sizeof(*act));

		if (flag_is(a, "-f", "--focus")) {
			act->kind = DACT_FOCUS;
			i++;
			if (i < argc && argv[i][0] != '-') {
				if (!parse_selector(argv[i], &act->sel, err, errlen)) {
					return false;
				}
				i++;
			} else {
				act->sel = out->target;
			}
		} else if (flag_is(a, "-a", "--activate")) {
			act->kind = DACT_ACTIVATE;
			i++;
			if (i < argc && argv[i][0] != '-') {
				if (!parse_selector(argv[i], &act->sel, err, errlen)) {
					return false;
				}
				i++;
			} else {
				act->sel = out->target;
			}
		} else if (flag_is(a, "-m", "--to-monitor")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-m requires a monitor selector");
				return false;
			}
			act->kind = DACT_TO_MONITOR;
			if (!parse_selector(argv[i], &act->sel, err, errlen)) {
				return false;
			}
			i++;
		} else if (flag_is(a, "-s", "--swap")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-s requires a selector");
				return false;
			}
			act->kind = DACT_SWAP;
			if (!parse_selector(argv[i], &act->sel, err, errlen)) {
				return false;
			}
			i++;
		} else if (flag_is(a, "-l", "--layout")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-l requires tiled|monocle|next|prev");
				return false;
			}
			if (strcmp(argv[i], "tiled") != 0 && strcmp(argv[i], "monocle") != 0 &&
			    strcmp(argv[i], "next") != 0 && strcmp(argv[i], "prev") != 0) {
				snprintf(err, errlen, "invalid layout '%s'", argv[i]);
				return false;
			}
			act->kind = DACT_LAYOUT;
			snprintf(act->str, sizeof(act->str), "%s", argv[i]);
			i++;
		} else if (flag_is(a, "-n", "--rename")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-n requires a name");
				return false;
			}
			act->kind = DACT_RENAME;
			snprintf(act->str, sizeof(act->str), "%s", argv[i]);
			i++;
		} else if (flag_is(a, "-r", "--remove")) {
			act->kind = DACT_REMOVE;
			i++;
		} else if (flag_is(a, "-R", "--reset")) {
			act->kind = DACT_RESET;
			i++;
		} else if (strcmp(a, "--add-void") == 0) {
			act->kind = DACT_ADD_VOID;
			i++;
			if (i < argc && argv[i][0] != '-') {
				if (!parse_selector(argv[i], &act->sel, err, errlen)) {
					return false;
				}
				i++;
			} else {
				act->sel.ref = SEL_FOCUSED;
			}
		} else {
			snprintf(err, errlen, "unknown desktop flag '%s'", a);
			return false;
		}
		out->action_count++;
	}
	return true;
}

static bool parse_monitor(int argc, char **argv, struct ipc_monitor_command *out, char *err,
			  size_t errlen) {
	memset(out, 0, sizeof(*out));
	int i = 0;
	if (i < argc && argv[i][0] != '-') {
		if (!parse_selector(argv[i], &out->target, err, errlen)) {
			return false;
		}
		i++;
	} else {
		out->target.ref = SEL_FOCUSED;
	}

	while (i < argc) {
		const char *a = argv[i];
		if (out->action_count >= 8) {
			snprintf(err, errlen, "too many monitor actions");
			return false;
		}
		struct ipc_monitor_action *act = &out->actions[out->action_count];
		memset(act, 0, sizeof(*act));

		if (flag_is(a, "-f", "--focus")) {
			act->kind = MACT_FOCUS;
			i++;
			if (i < argc && argv[i][0] != '-') {
				if (!parse_selector(argv[i], &act->sel, err, errlen)) {
					return false;
				}
				i++;
			} else {
				act->sel.ref = SEL_FOCUSED;
			}
		} else if (flag_is(a, "-d", "--reset-desktops")) {
			act->kind = MACT_RESET_DESKTOPS;
			i++;
			while (i < argc && argv[i][0] != '-' && act->name_count < IPC_MAX_NAMES) {
				snprintf(act->names[act->name_count++], 64, "%s", argv[i]);
				i++;
			}
			if (act->name_count == 0) {
				snprintf(err, errlen, "-d requires at least one desktop name");
				return false;
			}
		} else if (flag_is(a, "-a", "--add-desktops")) {
			act->kind = MACT_ADD_DESKTOPS;
			i++;
			while (i < argc && argv[i][0] != '-' && act->name_count < IPC_MAX_NAMES) {
				snprintf(act->names[act->name_count++], 64, "%s", argv[i]);
				i++;
			}
			if (act->name_count == 0) {
				snprintf(err, errlen, "-a requires at least one desktop name");
				return false;
			}
		} else if (flag_is(a, "-o", "--reorder-desktops")) {
			act->kind = MACT_REORDER_DESKTOPS;
			i++;
			while (i < argc && argv[i][0] != '-' && act->name_count < IPC_MAX_NAMES) {
				snprintf(act->names[act->name_count++], 64, "%s", argv[i]);
				i++;
			}
			if (act->name_count == 0) {
				snprintf(err, errlen, "-o requires at least one desktop name");
				return false;
			}
		} else if (flag_is(a, "-s", "--swap")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-s requires a selector");
				return false;
			}
			act->kind = MACT_SWAP;
			if (!parse_selector(argv[i], &act->sel, err, errlen)) {
				return false;
			}
			i++;
		} else if (flag_is(a, "-n", "--rename")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-n requires a name");
				return false;
			}
			act->kind = MACT_RENAME;
			snprintf(act->str, sizeof(act->str), "%s", argv[i]);
			i++;
		} else if (strcmp(a, "--mode") == 0) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "--mode requires WxH@RATEHz");
				return false;
			}
			act->kind = MACT_MODE;
			snprintf(act->str, sizeof(act->str), "%s", argv[i]);
			i++;
		} else if (strcmp(a, "--scale") == 0) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "--scale requires a factor");
				return false;
			}
			act->kind = MACT_SCALE;
			char *end = NULL;
			act->scale = strtod(argv[i], &end);
			if (end == argv[i] || *end != '\0' ||
			    !shale_output_scale_valid(act->scale)) {
				snprintf(err, errlen,
					 "--scale requires a factor from %.1f "
					 "to %.1f, got '%s'",
					 SHALE_OUTPUT_SCALE_MIN, SHALE_OUTPUT_SCALE_MAX, argv[i]);
				return false;
			}
			i++;
		} else if (strcmp(a, "--pos") == 0) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "--pos requires X,Y");
				return false;
			}
			int x = 0, y = 0;
			if (sscanf(argv[i], "%d,%d", &x, &y) != 2) {
				snprintf(err, errlen, "invalid --pos value '%s'", argv[i]);
				return false;
			}
			act->kind = MACT_POS;
			act->x = x;
			act->y = y;
			i++;
		} else if (strcmp(a, "--transform") == 0) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "--transform requires a value");
				return false;
			}
			enum wl_output_transform transform;
			if (!shale_output_transform_parse(argv[i], &transform)) {
				snprintf(err, errlen, "invalid transform '%s'", argv[i]);
				return false;
			}
			act->kind = MACT_TRANSFORM;
			act->transform = transform;
			i++;
		} else if (strcmp(a, "--enabled") == 0) {
			i++;
			if (i >= argc ||
			    (strcmp(argv[i], "true") != 0 && strcmp(argv[i], "false") != 0)) {
				snprintf(err, errlen, "--enabled requires true or false");
				return false;
			}
			act->kind = MACT_ENABLED;
			act->enabled = strcmp(argv[i], "true") == 0;
			i++;
		} else if (strcmp(a, "--primary") == 0) {
			act->kind = MACT_PRIMARY;
			i++;
		} else if (strcmp(a, "--mirror") == 0) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen,
					 "--mirror requires a source monitor "
					 "selector or off");
				return false;
			}
			act->kind = MACT_MIRROR;
			act->enabled = strcmp(argv[i], "off") != 0;
			if (act->enabled && !parse_selector(argv[i], &act->sel, err, errlen)) {
				return false;
			}
			i++;
		} else {
			snprintf(err, errlen, "unknown monitor flag '%s'", a);
			return false;
		}
		out->action_count++;
	}
	return true;
}

static bool parse_group(int argc, char **argv, struct ipc_group_command *out, char *err,
			size_t errlen) {
	memset(out, 0, sizeof(*out));
	int i = 0;

	while (i < argc) {
		const char *a = argv[i];
		if (flag_is(a, "-r", "--role")) {
			i++;
			if (i + 1 >= argc) {
				snprintf(err, errlen, "-r requires NAME IDENTITY");
				return false;
			}
			if (out->action_count >= 8) {
				snprintf(err, errlen, "too many group actions");
				return false;
			}
			struct ipc_group_action *act = &out->actions[out->action_count];
			memset(act, 0, sizeof(*act));
			act->kind = GACT_DEFINE_ROLE;
			snprintf(act->role_name, sizeof(act->role_name), "%s", argv[i]);
			snprintf(act->identity_or_policy, sizeof(act->identity_or_policy), "%s",
				 argv[i + 1]);
			out->action_count++;
			i += 2;
		} else if (strcmp(a, "--policy") == 0) {
			i++;
			if (i + 1 >= argc) {
				snprintf(err, errlen, "--policy requires NAME POLICY");
				return false;
			}
			const char *policy = argv[i + 1];
			if (strcmp(policy, "park") != 0 && strcmp(policy, "collapse") != 0 &&
			    strcmp(policy, "move_to_fallback") != 0) {
				snprintf(err, errlen, "invalid policy '%s'", policy);
				return false;
			}
			if (out->action_count >= 8) {
				snprintf(err, errlen, "too many group actions");
				return false;
			}
			struct ipc_group_action *act = &out->actions[out->action_count];
			memset(act, 0, sizeof(*act));
			act->kind = GACT_ROLE_POLICY;
			snprintf(act->role_name, sizeof(act->role_name), "%s", argv[i]);
			snprintf(act->identity_or_policy, sizeof(act->identity_or_policy), "%s",
				 policy);
			out->action_count++;
			i += 2;
		} else if (strcmp(a, "--fallback") == 0) {
			i++;
			if (i + 1 >= argc) {
				snprintf(err, errlen, "--fallback requires NAME ROLE");
				return false;
			}
			const char *name = argv[i];
			const char *role = argv[i + 1];
			struct ipc_group_action *prev = NULL;
			if (out->action_count > 0) {
				prev = &out->actions[out->action_count - 1];
			}
			if (prev != NULL && prev->kind == GACT_ROLE_POLICY &&
			    strcmp(prev->role_name, name) == 0) {
				snprintf(prev->fallback_role, sizeof(prev->fallback_role), "%s",
					 role);
			} else {
				if (out->action_count >= 8) {
					snprintf(err, errlen, "too many group actions");
					return false;
				}
				struct ipc_group_action *act = &out->actions[out->action_count];
				memset(act, 0, sizeof(*act));
				act->kind = GACT_ROLE_POLICY;
				snprintf(act->role_name, sizeof(act->role_name), "%s", name);
				snprintf(act->fallback_role, sizeof(act->fallback_role), "%s",
					 role);
				out->action_count++;
			}
			i += 2;
		} else if (flag_is(a, "-g", "--group")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-g requires NAME MEMBER...");
				return false;
			}
			if (out->action_count >= 8) {
				snprintf(err, errlen, "too many group actions");
				return false;
			}
			struct ipc_group_action *act = &out->actions[out->action_count];
			memset(act, 0, sizeof(*act));
			act->kind = GACT_DEFINE_GROUP;
			snprintf(act->group_name, sizeof(act->group_name), "%s", argv[i]);
			i++;
			while (i < argc && argv[i][0] != '-' && act->member_count < IPC_MAX_NAMES) {
				char *sep = strchr(argv[i], ':');
				if (sep == NULL) {
					snprintf(err, errlen,
						 "invalid group member '%s', "
						 "expected role:desktop",
						 argv[i]);
					return false;
				}
				size_t rolelen = (size_t)(sep - argv[i]);
				if (rolelen >= sizeof(act->member_roles[0])) {
					rolelen = sizeof(act->member_roles[0]) - 1;
				}
				memcpy(act->member_roles[act->member_count], argv[i], rolelen);
				act->member_roles[act->member_count][rolelen] = '\0';
				snprintf(act->member_desktops[act->member_count],
					 sizeof(act->member_desktops[0]), "%s", sep + 1);
				act->member_count++;
				i++;
			}
			if (act->member_count == 0) {
				snprintf(err, errlen, "-g requires at least one member");
				return false;
			}
			out->action_count++;
		} else if (flag_is(a, "-a", "--activate")) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-a requires a group NAME");
				return false;
			}
			if (out->action_count >= 8) {
				snprintf(err, errlen, "too many group actions");
				return false;
			}
			struct ipc_group_action *act = &out->actions[out->action_count];
			memset(act, 0, sizeof(*act));
			act->kind = GACT_ACTIVATE;
			snprintf(act->group_name, sizeof(act->group_name), "%s", argv[i]);
			out->action_count++;
			i++;
		} else if (flag_is(a, "-m", "--move")) {
			i++;
			if (i + 1 >= argc) {
				snprintf(err, errlen, "-m requires ROLE MONITOR_SEL");
				return false;
			}
			if (out->action_count >= 8) {
				snprintf(err, errlen, "too many group actions");
				return false;
			}
			struct ipc_group_action *act = &out->actions[out->action_count];
			memset(act, 0, sizeof(*act));
			act->kind = GACT_RECLAIM;
			snprintf(act->role_name, sizeof(act->role_name), "%s", argv[i]);
			if (!parse_selector(argv[i + 1], &act->sel, err, errlen)) {
				return false;
			}
			out->action_count++;
			i += 2;
		} else {
			snprintf(err, errlen, "unknown group flag '%s'", a);
			return false;
		}
	}
	return true;
}

static bool parse_query(int argc, char **argv, struct ipc_query_command *out, char *err,
			size_t errlen) {
	memset(out, 0, sizeof(*out));
	for (int i = 0; i < argc; i++) {
		const char *a = argv[i];
		if (flag_is(a, "-N", "--nodes")) {
			out->nodes = true;
		} else if (flag_is(a, "-D", "--desktops")) {
			out->desktops = true;
		} else if (flag_is(a, "-M", "--monitors")) {
			out->monitors = true;
		} else if (flag_is(a, "-T", "--tree")) {
			out->tree = true;
		} else if (flag_is(a, "-H", "--history")) {
			out->history = true;
		} else if (flag_is(a, "-S", "--stack")) {
			out->stack = true;
		} else if (strcmp(a, "--windows") == 0) {
			out->windows = true;
		} else if (strcmp(a, "--names") == 0) {
			out->names = true;
		} else if (strcmp(a, "--effects") == 0) {
			out->effects = true;
		} else if (strcmp(a, "--perf") == 0) {
			out->perf = true;
		} else if (strcmp(a, "--blur") == 0) {
			out->blur = true;
		} else if (flag_is(a, "-R", "--roles")) {
			out->roles = true;
		} else if (flag_is(a, "-G", "--groups")) {
			out->groups = true;
		} else if (strcmp(a, "--json") == 0) {
			out->json = true;
		} else if (strcmp(a, "-m") == 0) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-m requires a monitor selector");
				return false;
			}
			out->has_m_sel = true;
			if (!parse_selector(argv[i], &out->m_sel, err, errlen)) {
				return false;
			}
		} else if (strcmp(a, "-d") == 0) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-d requires a desktop selector");
				return false;
			}
			out->has_d_sel = true;
			if (!parse_selector(argv[i], &out->d_sel, err, errlen)) {
				return false;
			}
		} else if (strcmp(a, "-n") == 0) {
			i++;
			if (i >= argc) {
				snprintf(err, errlen, "-n requires a node selector");
				return false;
			}
			out->has_n_sel = true;
			if (!parse_selector(argv[i], &out->n_sel, err, errlen)) {
				return false;
			}
		} else {
			snprintf(err, errlen, "unknown query flag '%s'", a);
			return false;
		}
	}
	if (!out->nodes && !out->desktops && !out->monitors && !out->tree && !out->history &&
	    !out->stack && !out->windows && !out->effects && !out->perf && !out->blur &&
	    !out->roles && !out->groups) {
		snprintf(err, errlen,
			 "query requires at least one of "
			 "-N/-D/-M/-T/-H/-S/-R/-G/--windows/--effects/--perf/"
			 "--blur");
		return false;
	}
	return true;
}

static bool parse_rule(int argc, char **argv, struct ipc_rule_command *out, char *err,
		       size_t errlen) {
	memset(out, 0, sizeof(*out));
	if (argc == 0) {
		snprintf(err, errlen, "rule requires -a/-r/-l");
		return false;
	}
	const char *a = argv[0];
	if (flag_is(a, "-a", "--add")) {
		if (argc < 2) {
			snprintf(err, errlen, "-a requires PATTERN [OPT...]");
			return false;
		}
		out->verb = RULE_ADD;
		snprintf(out->pattern, sizeof(out->pattern), "%s", argv[1]);
		out->options_raw[0] = '\0';
		for (int i = 2; i < argc; i++) {
			if (i > 2) {
				strncat(out->options_raw, " ",
					sizeof(out->options_raw) - strlen(out->options_raw) - 1);
			}
			strncat(out->options_raw, argv[i],
				sizeof(out->options_raw) - strlen(out->options_raw) - 1);
		}
		return true;
	}
	if (flag_is(a, "-r", "--remove")) {
		if (argc < 2) {
			snprintf(err, errlen, "-r requires INDEX|all");
			return false;
		}
		out->verb = RULE_REMOVE;
		snprintf(out->remove_arg, sizeof(out->remove_arg), "%s", argv[1]);
		return true;
	}
	if (flag_is(a, "-l", "--list")) {
		out->verb = RULE_LIST;
		return true;
	}
	snprintf(err, errlen, "unknown rule flag '%s'", a);
	return false;
}

static bool parse_config(int argc, char **argv, struct ipc_config_command *out, char *err,
			 size_t errlen) {
	memset(out, 0, sizeof(*out));
	int i = 0;
	if (i < argc && strcmp(argv[i], "-r") == 0) {
		i++;
		if (i >= argc) {
			snprintf(err, errlen, "-r requires a ROLE name");
			return false;
		}
		out->has_scope = true;
		out->scope_is_role = true;
		snprintf(out->scope_role_name, sizeof(out->scope_role_name), "%s", argv[i]);
		i++;
	} else if (i < argc && (strcmp(argv[i], "-m") == 0 || strcmp(argv[i], "-d") == 0)) {
		out->scope_is_monitor = strcmp(argv[i], "-m") == 0;
		i++;
		if (i >= argc) {
			const char *flag = "-d";
			if (out->scope_is_monitor) {
				flag = "-m";
			}
			snprintf(err, errlen, "%s requires a selector", flag);
			return false;
		}
		out->has_scope = true;
		if (!parse_selector(argv[i], &out->scope, err, errlen)) {
			return false;
		}
		i++;
	}
	if (i >= argc) {
		snprintf(err, errlen, "config requires a KEY");
		return false;
	}
	snprintf(out->key, sizeof(out->key), "%s", argv[i]);
	i++;
	if (i < argc) {
		out->has_value = true;
		snprintf(out->value, sizeof(out->value), "%s", argv[i]);
		i++;
	}
	if (i != argc) {
		snprintf(err, errlen, "unexpected trailing arguments to config");
		return false;
	}
	return true;
}

static bool parse_wm(int argc, char **argv, struct ipc_wm_command *out, char *err, size_t errlen) {
	memset(out, 0, sizeof(*out));
	if (argc == 0) {
		snprintf(err, errlen, "wm requires a flag");
		return false;
	}
	const char *a = argv[0];
	if (flag_is(a, "-d", "--dump-state")) {
		out->verb = WM_DUMP_STATE;
		return true;
	}
	if (flag_is(a, "-l", "--load-state")) {
		if (argc < 2) {
			snprintf(err, errlen, "-l requires a FILE");
			return false;
		}
		out->verb = WM_LOAD_STATE;
		snprintf(out->arg, sizeof(out->arg), "%s", argv[1]);
		return true;
	}
	if (flag_is(a, "-r", "--restart")) {
		out->verb = WM_RESTART;
		return true;
	}
	if (flag_is(a, "-R", "--restart-hard")) {
		out->verb = WM_RESTART_HARD;
		return true;
	}
	if (flag_is(a, "-q", "--quit")) {
		out->verb = WM_QUIT;
		return true;
	}
	if (flag_is(a, "-g", "--get-status")) {
		out->verb = WM_GET_STATUS;
		return true;
	}
	if (strcmp(a, "--bind") == 0) {
		if (argc < 4) {
			snprintf(err, errlen, "--bind requires COMBO -- CMD...");
			return false;
		}
		if (strcmp(argv[2], "--") != 0) {
			snprintf(err, errlen, "--bind requires a literal '--' before CMD");
			return false;
		}
		out->verb = WM_BIND;
		snprintf(out->combo, sizeof(out->combo), "%s", argv[1]);
		out->command_argc = 0;
		for (int i = 3; i < argc && out->command_argc < SHALE_MAX_BIND_ARGS; i++) {
			snprintf(out->command_argv[out->command_argc], sizeof(out->command_argv[0]),
				 "%s", argv[i]);
			out->command_argc++;
		}
		return true;
	}
	if (strcmp(a, "--unbind") == 0) {
		if (argc < 2) {
			snprintf(err, errlen, "--unbind requires a COMBO");
			return false;
		}
		out->verb = WM_UNBIND;
		snprintf(out->arg, sizeof(out->arg), "%s", argv[1]);
		return true;
	}
	if (strcmp(a, "--binds") == 0) {
		out->verb = WM_BINDS;
		return true;
	}
	snprintf(err, errlen, "unknown wm flag '%s'", a);
	return false;
}

static bool parse_easymotion(int argc, char **argv, struct ipc_easymotion_command *out, char *err,
			     size_t errlen) {
	memset(out, 0, sizeof(*out));
	size_t used = 0;
	for (int i = 0; i < argc; i++) {
		if (i > 0) {
			if (used + 1 >= sizeof(out->action)) {
				snprintf(err, errlen, "easymotion action is too long");
				return false;
			}
			out->action[used++] = ' ';
			out->action[used] = '\0';
		}
		size_t len = strlen(argv[i]);
		if (used + len >= sizeof(out->action)) {
			snprintf(err, errlen, "easymotion action is too long");
			return false;
		}
		memcpy(out->action + used, argv[i], len + 1);
		used += len;
	}
	return true;
}

static bool parse_overview(int argc, char **argv, struct ipc_overview_command *out, char *err,
			   size_t errlen) {
	memset(out, 0, sizeof(*out));
	int i = 0;
	if (argc == 0 || argv[0][0] == '-') {
		out->verb = OVERVIEW_TOGGLE;
	} else if (strcmp(argv[0], "toggle") == 0) {
		out->verb = OVERVIEW_TOGGLE;
		i++;
	} else if (strcmp(argv[0], "open") == 0) {
		out->verb = OVERVIEW_OPEN;
		i++;
	} else if (strcmp(argv[0], "close") == 0) {
		out->verb = OVERVIEW_CLOSE;
		i++;
	} else {
		snprintf(err, errlen, "unknown overview verb '%s'", argv[0]);
		return false;
	}
	while (i < argc) {
		const char *flag = argv[i++];
		char *dest = NULL;
		size_t destlen = 0;
		if (strcmp(flag, "--mode") == 0) {
			dest = out->mode;
			destlen = sizeof(out->mode);
		} else if (strcmp(flag, "--filter") == 0) {
			dest = out->filter;
			destlen = sizeof(out->filter);
		} else if (strcmp(flag, "--layout") == 0) {
			dest = out->layout;
			destlen = sizeof(out->layout);
		} else if (strcmp(flag, "--action") == 0) {
			dest = out->action;
			destlen = sizeof(out->action);
		} else if (strcmp(flag, "--reverse") == 0) {
			out->reverse = true;
			continue;
		} else {
			snprintf(err, errlen, "unknown overview flag '%s'", flag);
			return false;
		}
		if (i >= argc) {
			snprintf(err, errlen, "%s requires a value", flag);
			return false;
		}
		snprintf(dest, destlen, "%s", argv[i++]);
	}
	return true;
}

static bool parse_scratchpad(int argc, char **argv, struct ipc_scratchpad_command *out, char *err,
			     size_t errlen) {
	memset(out, 0, sizeof(*out));
	if (argc == 0) {
		snprintf(err, errlen, "scratchpad requires a verb");
		return false;
	}
	const char *v = argv[0];
	if (strcmp(v, "toggle") == 0) {
		out->verb = SCRATCH_TOGGLE;
		if (argc >= 2) {
			if (strcmp(argv[1], "last") == 0) {
				out->last = true;
			} else {
				out->has_profile = true;
				snprintf(out->profile, sizeof(out->profile), "%s", argv[1]);
			}
		}
	} else if (strcmp(v, "hide") == 0) {
		out->verb = SCRATCH_HIDE;
		if (argc >= 2) {
			out->has_profile = true;
			snprintf(out->profile, sizeof(out->profile), "%s", argv[1]);
		}
	} else if (strcmp(v, "hide_focused") == 0) {
		out->verb = SCRATCH_HIDE_FOCUSED;
	} else if (strcmp(v, "close") == 0) {
		out->verb = SCRATCH_CLOSE;
		if (argc >= 2) {
			out->has_profile = true;
			snprintf(out->profile, sizeof(out->profile), "%s", argv[1]);
		}
	} else if (strcmp(v, "cycle") == 0) {
		out->verb = SCRATCH_CYCLE;
	} else if (strcmp(v, "list-profiles") == 0) {
		out->verb = SCRATCH_LIST_PROFILES;
	} else if (strcmp(v, "promote") == 0) {
		out->verb = SCRATCH_PROMOTE;
		if (argc >= 2) {
			if (strcmp(argv[1], "last") == 0) {
				out->last = true;
			} else {
				out->has_profile = true;
				snprintf(out->profile, sizeof(out->profile), "%s", argv[1]);
			}
		}
	} else if (strcmp(v, "demote") == 0 || strcmp(v, "move") == 0) {
		out->verb = v[0] == 'd' ? SCRATCH_DEMOTE : SCRATCH_MOVE;
		if (argc >= 2) {
			out->has_profile = true;
			snprintf(out->profile, sizeof(out->profile), "%s", argv[1]);
		}
	} else {
		snprintf(err, errlen, "unknown scratchpad verb '%s'", v);
		return false;
	}
	return true;
}

static bool parse_subscribe(int argc, char **argv, struct ipc_subscribe_command *out, char *err,
			    size_t errlen) {
	memset(out, 0, sizeof(*out));
	for (int i = 0; i < argc; i++) {
		if (strcmp(argv[i], "--json") == 0) {
			out->json = true;
			continue;
		}
		if (!is_event_type_word(argv[i])) {
			snprintf(err, errlen, "unknown event type '%s'", argv[i]);
			return false;
		}
		if (out->event_type_count >= IPC_MAX_EVENT_TYPES) {
			snprintf(err, errlen, "too many event types");
			return false;
		}
		snprintf(out->event_types[out->event_type_count++], 32, "%s", argv[i]);
	}
	return true;
}

bool ipc_parse(int argc, char **argv, struct ipc_command *out, char *errbuf, size_t errbuf_len) {
	memset(out, 0, sizeof(*out));
	if (argc < 1) {
		snprintf(errbuf, errbuf_len, "empty command");
		return false;
	}
	const char *subj = argv[0];
	int rargc = argc - 1;
	char **rargv = argv + 1;

	if (strcmp(subj, "node") == 0) {
		out->subject = SUBJ_NODE;
		return parse_node(rargc, rargv, &out->u.node, errbuf, errbuf_len);
	}
	if (strcmp(subj, "desktop") == 0 || strcmp(subj, "workspace") == 0) {
		out->subject = SUBJ_DESKTOP;
		return parse_desktop(rargc, rargv, &out->u.desktop, errbuf, errbuf_len);
	}
	if (strcmp(subj, "monitor") == 0) {
		out->subject = SUBJ_MONITOR;
		return parse_monitor(rargc, rargv, &out->u.monitor, errbuf, errbuf_len);
	}
	if (strcmp(subj, "group") == 0) {
		out->subject = SUBJ_GROUP;
		return parse_group(rargc, rargv, &out->u.group, errbuf, errbuf_len);
	}
	if (strcmp(subj, "query") == 0) {
		out->subject = SUBJ_QUERY;
		return parse_query(rargc, rargv, &out->u.query, errbuf, errbuf_len);
	}
	if (strcmp(subj, "rule") == 0) {
		out->subject = SUBJ_RULE;
		return parse_rule(rargc, rargv, &out->u.rule, errbuf, errbuf_len);
	}
	if (strcmp(subj, "config") == 0) {
		out->subject = SUBJ_CONFIG;
		return parse_config(rargc, rargv, &out->u.config, errbuf, errbuf_len);
	}
	if (strcmp(subj, "wm") == 0) {
		out->subject = SUBJ_WM;
		return parse_wm(rargc, rargv, &out->u.wm, errbuf, errbuf_len);
	}
	if (strcmp(subj, "easymotion") == 0) {
		out->subject = SUBJ_EASYMOTION;
		return parse_easymotion(rargc, rargv, &out->u.easymotion, errbuf, errbuf_len);
	}
	if (strcmp(subj, "overview") == 0) {
		out->subject = SUBJ_OVERVIEW;
		return parse_overview(rargc, rargv, &out->u.overview, errbuf, errbuf_len);
	}
	if (strcmp(subj, "scratchpad") == 0) {
		out->subject = SUBJ_SCRATCHPAD;
		return parse_scratchpad(rargc, rargv, &out->u.scratchpad, errbuf, errbuf_len);
	}
	if (strcmp(subj, "subscribe") == 0) {
		out->subject = SUBJ_SUBSCRIBE;
		return parse_subscribe(rargc, rargv, &out->u.subscribe, errbuf, errbuf_len);
	}
	snprintf(errbuf, errbuf_len, "unknown subject '%s'", subj);
	return false;
}
