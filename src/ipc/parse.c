// SPDX-License-Identifier: BSD-2-Clause
/* The words of a command become a struct ipc_command. The flags of node, subspace and monitor are
 * rows of a table, and scripts/gen-reference.py compares the rows with docs/ipc.md. The other
 * subjects have few words, each in its own form. */
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"

/* Pixel arguments are cast to int; this bound keeps the cast defined. */
#define PIXEL_ARG_MAX 1000000.0
#define VIEW_ARG_MAX 1000.0
#define NODE_WORD_MAX 31

/* The words after the subject, and where the reader is. */
struct words {
	int argc;
	char **argv;
	int next;
	char *err;
	size_t errlen;
};

static bool fail(struct words *in, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static bool fail(struct words *in, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(in->err, in->errlen, fmt, ap);
	va_end(ap);
	return false;
}

static int count_left(const struct words *in) { return in->argc - in->next; }

/* The next word, or NULL with the error `missing`. */
static const char *take_word(struct words *in, const char *missing) {
	if (count_left(in) == 0) {
		fail(in, "%s", missing);
		return NULL;
	}
	return in->argv[in->next++];
}

/* A finite number in [min, max] with no trailing text; isfinite() also rejects nan. */
static bool read_double(struct words *in, const char *flag, const char *text, double min,
			double max, double *out) {
	char *end = NULL;
	double v = strtod(text, &end);
	if (end == text || *end != '\0' || !isfinite(v) || v < min || v > max) {
		return fail(in, "%s requires a number from %.10g to %.10g, got '%s'", flag, min,
			    max, text);
	}
	*out = v;
	return true;
}

/* Copies an argument into a fixed field; refuses it instead of cutting it. */
static bool copy_arg(char *dst, size_t dstlen, const char *src, char *err, size_t errlen) {
	size_t len = strlen(src);
	if (len >= dstlen) {
		snprintf(err, errlen, "argument '%.24s...' is too long (max %zu bytes)", src,
			 dstlen - 1);
		return false;
	}
	memcpy(dst, src, len + 1);
	return true;
}

static bool copy_word(struct words *in, const char *word, char *dst, size_t dstlen) {
	return copy_arg(dst, dstlen, word, in->err, in->errlen);
}

static bool read_selector(struct words *in, const char *word, struct ipc_selector *sel) {
	return ipc_parse_selector(word, sel, in->err, in->errlen);
}

static bool flag_is(const char *a, const char *shortf, const char *longf) {
	return strcmp(a, shortf) == 0 || strcmp(a, longf) == 0;
}

/* The first word of a selector, when it is no direction and no name. */
static const struct ipc_name selector_refs[] = {
    {SEL_FOCUSED, "focused"},
    {SEL_LAST, "last"},
    {SEL_NEWEST, "newest"},
    {SEL_BIGGEST, "biggest"},
    {SEL_NEXT, "next"},
    {SEL_PREV, "prev"},
    {0, NULL},
};

static bool is_filter_word(const char *w) {
	const char *s = w;
	if (w[0] == '~' || w[0] == '!') {
		s = w + 1;
	}
	int filt;
	return ipc_value_of(ipc_filters, s, &filt);
}

bool ipc_parse_selector(const char *tok, struct ipc_selector *sel, char *err, size_t errlen) {
	memset(sel, 0, sizeof(*sel));
	sel->present = true;

	char buf[256];
	if (!copy_arg(buf, sizeof(buf), tok, err, errlen)) {
		return false;
	}

	char *segs[1 + IPC_MAX_FILTERS + 2];
	int nseg = 0;
	char *save = NULL;
	for (char *s = strtok_r(buf, ".", &save); s != NULL; s = strtok_r(NULL, ".", &save)) {
		if (nseg == (int)(sizeof(segs) / sizeof(segs[0]))) {
			snprintf(err, errlen, "selector has more than %d parts",
				 (int)(sizeof(segs) / sizeof(segs[0])));
			return false;
		}
		segs[nseg++] = s;
	}
	if (nseg == 0) {
		snprintf(err, errlen, "empty selector");
		return false;
	}

	int start = 1;
	int ref, dir;
	const char *base = segs[0];
	if (is_filter_word(base)) {
		sel->ref = SEL_FOCUSED;
		start = 0;
	} else if (ipc_value_of(selector_refs, base, &ref)) {
		sel->ref = (enum ipc_sel_ref)ref;
	} else if (ipc_value_of(ipc_dirs, base, &dir)) {
		sel->ref = SEL_DIR;
		sel->dir = (enum shale_direction)dir;
	} else {
		sel->ref = SEL_NAME;
		if (!copy_arg(sel->name, sizeof(sel->name), base, err, errlen)) {
			return false;
		}
	}

	for (int i = start; i < nseg; i++) {
		const char *seg = segs[i];
		if (strcmp(seg, "parent") == 0) {
			sel->parents++;
			continue;
		}
		if (sel->parents > 0) {
			snprintf(err, errlen, "'.parent' comes last in a selector, not '.%s'", seg);
			return false;
		}
		if (strcmp(seg, "local") == 0) {
			sel->local = true;
			continue;
		}
		if (!is_filter_word(seg)) {
			snprintf(err, errlen, "unknown selector modifier '%s'%s", seg,
				 ipc_renamed("filter", seg));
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
		int filt = 0;
		ipc_value_of(ipc_filters, name, &filt);
		f->filt = (enum ipc_sel_filter)filt;
	}
	return true;
}

/* --- the flags of node, subspace and monitor */
struct flag {
	const char *name, *long_name; /* name: NULL when it has only the long one */
	int kind;		      /* of the action */
	enum {
		NOTHING,
		SELECTOR,
		SELECTOR_OR_NONE,
		SELECTOR_OR_TARGET, /* without one the target of the command */
		TEXT,
		WORD, /* one of `words` */
		OWN,  /* what `read` takes */
	} takes;
	const char *missing; /* the error without an argument */
	const struct ipc_name *words;
	const char *invalid; /* the error for another word; NULL: as `missing` */

	/* `word` is the first argument. A row without `missing` takes each one itself. */
	bool (*read)(struct words *in, const char *word, struct ipc_action *act);
};

static const struct ipc_name switch_words[] = {{1, "on"}, {0, "off"}, {2, "toggle"}, {0, NULL}};

/* FLAG[=on|off|toggle] */
static bool read_node_flag(struct words *in, const char *word, struct ipc_action *act) {
	const char *value = strchr(word, '=');
	act->ivalue = 2;
	if (value == NULL) {
		if (!copy_word(in, word, act->str, NODE_WORD_MAX + 1)) {
			return false;
		}
	} else {
		if (value - word > NODE_WORD_MAX) {
			return fail(in, "flag name is longer than %d bytes", NODE_WORD_MAX);
		}
		memcpy(act->str, word, (size_t)(value - word));
		if (!ipc_value_of(switch_words, value + 1, &act->ivalue)) {
			return fail(in, "invalid flag value '%s'", value + 1);
		}
	}
	int flag;
	if (!ipc_value_of(ipc_node_flags, act->str, &flag) ||
	    flag == SHALE_WINDOW_FLAG_BORDERLESS) {
		return fail(in, "unknown window flag '%s'%s", act->str,
			    ipc_renamed("window flag", act->str));
	}
	return true;
}

/* [~]DIR */
static bool read_preselect(struct words *in, const char *word, struct ipc_action *act) {
	act->ivalue = word[0] == '~';
	word += act->ivalue;
	int dir;
	if (!ipc_value_of(ipc_dirs, word, &dir)) {
		return fail(in, "invalid direction '%s'", word);
	}
	act->d1 = dir;
	return true;
}

static bool read_preselect_ratio(struct words *in, const char *word, struct ipc_action *act) {
	return read_double(in, "-o", word, 0.0, 1.0, &act->d1);
}

/* RATIO|next|prev */
static bool read_ratio(struct words *in, const char *word, struct ipc_action *act) {
	act->ivalue = strcmp(word, "next") == 0;
	if (act->ivalue || strcmp(word, "prev") == 0) {
		act->kind = NACT_WIDTH;
		return true;
	}
	return read_double(in, "-r", word, 0.0, 1.0, &act->d1);
}

static const char tab_order_usage[] = "--tab-order requires a number from 0, next or prev";
static const struct ipc_name tab_steps[] = {{1, "next"}, {0, "prev"}, {0, NULL}};

/* N|next|prev */
static bool read_tab_order(struct words *in, const char *word, struct ipc_action *act) {
	int next;
	if (ipc_value_of(tab_steps, word, &next)) {
		act->d1 = next ? 1 : -1;
		return true;
	}
	char *end = NULL;
	long place = strtol(word, &end, 10);
	if (end == word || *end != '\0' || place < 0 || place > SHALE_TAB_ORDER_MAX) {
		return fail(in, "%s, got '%s'", tab_order_usage, word);
	}
	act->ivalue = (int)place;
	return true;
}

/* DX DY */
static bool take_pair(struct words *in, const char *flag, double max, struct ipc_action *act) {
	const char *x = in->argv[in->next++], *y = in->argv[in->next++];
	return read_double(in, flag, x, -max, max, &act->d1) &&
	       read_double(in, flag, y, -max, max, &act->d2);
}

/* DX DY|DIR */
static bool read_move(struct words *in, const char *word, struct ipc_action *act) {
	(void)word;
	if (count_left(in) > 0 && ipc_value_of(ipc_dirs, in->argv[in->next], &act->ivalue)) {
		act->kind = NACT_MOVE_DIR;
		in->next++;
		return true;
	}
	if (count_left(in) < 2) {
		return fail(in, "-v requires DX DY or west|east|north|south");
	}
	return take_pair(in, "-v", PIXEL_ARG_MAX, act);
}

static const char place_usage[] = "--place requires X,Y,WIDTHxHEIGHT, each in pixels or %";

static bool read_place_box(struct words *in, const char *word, struct ipc_action *act) {
	struct shale_length place[4];
	if (strlen(word) >= sizeof(act->str) || !shale_place_parse(word, place)) {
		return fail(in, "%s, got '%.64s'", place_usage, word);
	}
	return copy_word(in, word, act->str, sizeof(act->str));
}

/* [DIR] */
static bool read_pick_place(struct words *in, const char *word, struct ipc_action *act) {
	(void)word;
	act->ivalue = -1;
	if (count_left(in) > 0 && ipc_value_of(ipc_dirs, in->argv[in->next], &act->ivalue)) {
		in->next++;
	}
	return true;
}

/* SEL north|south|east|west */
static const char drop_usage[] = "-D requires SEL and north|south|east|west";

static bool read_drop(struct words *in, const char *word, struct ipc_action *act) {
	static const struct ipc_name zones[] = {{SHALE_DROP_NORTH, "north"},
						{SHALE_DROP_SOUTH, "south"},
						{SHALE_DROP_EAST, "east"},
						{SHALE_DROP_WEST, "west"},
						{0, NULL}};
	if (!read_selector(in, word, &act->sel)) {
		return false;
	}
	const char *zone = take_word(in, drop_usage);
	return zone != NULL &&
	       (ipc_value_of(zones, zone, &act->ivalue) || fail(in, "%s", drop_usage));
}

/* SIDE DX DY */
static bool read_resize(struct words *in, const char *word, struct ipc_action *act) {
	if (count_left(in) < 3) {
		return fail(in, "-z requires SIDE DX DY");
	}
	word = in->argv[in->next++];
	if (!copy_word(in, word, act->str, NODE_WORD_MAX + 1)) {
		return false;
	}
	if (strcmp(word, "left") != 0 && strcmp(word, "right") != 0 && strcmp(word, "top") != 0 &&
	    strcmp(word, "bottom") != 0) {
		return fail(in, "invalid resize side '%s'", word);
	}
	return take_pair(in, "-z", PIXEL_ARG_MAX, act);
}

/* DIR COUNT */
static bool read_split(struct words *in, const char *word, struct ipc_action *act) {
	if (count_left(in) < 2) {
		return fail(in, "--split requires DIR COUNT");
	}
	word = in->argv[in->next++];
	if (!ipc_value_of(ipc_dirs, word, &act->ivalue)) {
		return fail(in, "invalid split direction '%s'", word);
	}
	word = in->argv[in->next++];
	char *end = NULL;
	long count = strtol(word, &end, 10);
	if (*word == '\0' || *end != '\0') {
		return fail(in, "--split count must be an integer");
	}
	if (count < 2) {
		return fail(in, "--split count must be at least 2");
	}
	if (count > 256) {
		return fail(in, "--split count must be at most 256");
	}
	act->d1 = (double)count;
	return true;
}

/* DX DY */
static bool read_pan(struct words *in, const char *word, struct ipc_action *act) {
	(void)word;
	if (count_left(in) < 2) {
		return fail(in, "-v requires DX DY");
	}
	return take_pair(in, "-v", VIEW_ARG_MAX, act);
}

static bool read_scale(struct words *in, const char *word, struct ipc_action *act) {
	char *end = NULL;
	act->d1 = strtod(word, &end);
	if (end == word || *end != '\0' || !shale_output_scale_valid(act->d1)) {
		return fail(in, "--scale requires a factor from %.1f to %.1f, got '%s'",
			    SHALE_OUTPUT_SCALE_MIN, SHALE_OUTPUT_SCALE_MAX, word);
	}
	return true;
}

/* X,Y */
static bool read_place(struct words *in, const char *word, struct ipc_action *act) {
	char *comma, *end = NULL;
	long left = strtol(word, &comma, 10), top = 0;
	bool pair = comma != word && *comma == ',';
	if (pair) {
		top = strtol(comma + 1, &end, 10);
	}
	if (!pair || end == comma + 1 || *end != '\0' || !shale_output_place_valid(left, top)) {
		return fail(in, "--position requires X,Y, each from -%d to %d, got '%s'",
			    SHALE_OUTPUT_PLACE_MAX, SHALE_OUTPUT_PLACE_MAX, word);
	}
	act->d1 = (double)left;
	act->d2 = (double)top;
	return true;
}

static bool read_transform(struct words *in, const char *word, struct ipc_action *act) {
	enum wl_output_transform transform;
	if (!shale_output_transform_parse(word, &transform)) {
		return fail(in, "invalid transform '%s'", word);
	}
	act->ivalue = transform;
	return true;
}

/* SEL|off */
static bool read_mirror(struct words *in, const char *word, struct ipc_action *act) {
	act->ivalue = strcmp(word, "off") != 0;
	return !act->ivalue || read_selector(in, word, &act->sel);
}

static const char zoom_usage[] = "--zoom requires +, -, off or a number from 1";

static bool read_zoom(struct words *in, const char *word, struct ipc_action *act) {
	static const struct ipc_name steps[] = {{1, "+"}, {-1, "-"}, {0, NULL}};
	if (ipc_value_of(steps, word, &act->ivalue)) {
		return true;
	}
	if (strcmp(word, "off") == 0) {
		act->d1 = 1;
		return true;
	}
	char *end = NULL;
	act->d1 = strtod(word, &end);
	if (end == word || *end != '\0' || !(act->d1 >= 1)) {
		return fail(in, "%s, got '%s'", zoom_usage, word);
	}
	return true;
}

/* KEY=VALUE, checked as an option of rule() in Lua. */
static bool check_option(struct words *in, const char *word) {
	const char *value = strchr(word, '=');
	char key[64], why[384];
	snprintf(key, sizeof(key), "%.*s", (int)strcspn(word, "="), word);
	struct shale_config_kv option = {key, value != NULL ? value + 1 : ""};
	if (!shale_rule_option_check(option, why, sizeof(why))) {
		return fail(in, "%s", why);
	}
	return value != NULL || fail(in, "option '%s' has no value", key);
}

/* Without a word it means all. */
static bool read_clear_override(struct words *in, const char *word, struct ipc_action *act) {
	(void)word;
	if (count_left(in) == 0 || in->argv[in->next][0] == '-') {
		return true;
	}
	return copy_word(in, in->argv[in->next++], act->option, sizeof(act->option));
}

static bool read_override(struct words *in, const char *word, struct ipc_action *act) {
	if (!check_option(in, word) || !copy_word(in, word, act->option, sizeof(act->option))) {
		return false;
	}
	char key[64];
	snprintf(key, sizeof(key), "%.*s", (int)strcspn(word, "="), word);
	const char *instead = shale_rule_option_instead(key);
	return instead == NULL ||
	       fail(in, "--override cannot change '%s' of an open window: %s", key, instead);
}

static const struct ipc_name axes[] = {
    {SHALE_TOP_BOTTOM, "horizontal"}, {SHALE_LEFT_RIGHT, "vertical"}, {0, NULL}};
static const struct ipc_name turns[] = {{1, "forward"}, {0, "backward"}, {0, NULL}};
static const struct ipc_name booleans[] = {{1, "true"}, {0, "false"}, {0, NULL}};

static const struct flag node_flags[] = {
    {"-f", "--focus", NACT_FOCUS, .takes = SELECTOR_OR_TARGET},
    {"-w", "--to-workspace", NACT_TO_WORKSPACE, .takes = SELECTOR,
     .missing = "-w requires a workspace selector"},
    {"-m", "--to-monitor", NACT_TO_MONITOR, .takes = SELECTOR,
     .missing = "-m requires a monitor selector"},
    {"-n", "--to-node", NACT_TO_NODE, .takes = SELECTOR, .missing = "-n requires a selector"},
    {NULL, "--tab", NACT_TAB, .takes = SELECTOR, .missing = "--tab requires a selector"},
    {NULL, "--tab-show", NACT_TAB_SHOW, .takes = WORD, .missing = "--tab-show requires next|prev",
     .words = tab_steps},
    {NULL, "--tab-order", NACT_TAB_ORDER, .takes = OWN, .missing = tab_order_usage,
     .read = read_tab_order},
    {NULL, "--untab", NACT_UNTAB, .takes = NOTHING},
    {"-s", "--swap", NACT_SWAP, .takes = SELECTOR, .missing = "-s requires a selector"},
    {"-g", "--flag", NACT_FLAG, .takes = OWN, .missing = "-g requires FLAG[=on|off|toggle]",
     .read = read_node_flag},
    {"-l", "--level", NACT_LEVEL, .takes = WORD, .missing = "-l requires below|normal|above",
     .words = ipc_levels, .invalid = "invalid level"},
    {"-t", "--state", NACT_STATE, .takes = WORD, .missing = "-t requires a state",
     .words = ipc_node_states, .invalid = "invalid state"},
    {"-p", "--preselect", NACT_PRESEL_DIR, .takes = OWN, .missing = "-p requires [~]DIR",
     .read = read_preselect},
    {"-o", "--preselect-ratio", NACT_PRESEL_RATIO, .takes = OWN, .missing = "-o requires a ratio",
     .read = read_preselect_ratio},
    {"-r", "--ratio", NACT_RATIO, .takes = OWN, .missing = "-r requires a ratio, next or prev",
     .read = read_ratio},
    {"-v", "--move", NACT_MOVE, .takes = OWN, .read = read_move},
    {NULL, "--place", NACT_PLACE, .takes = OWN, .missing = place_usage, .read = read_place_box},
    {NULL, "--pick-place", NACT_PICK_PLACE, .takes = OWN, .read = read_pick_place},
    {"-D", "--drop", NACT_DROP, .takes = OWN, .missing = drop_usage, .read = read_drop},
    {"-z", "--resize", NACT_RESIZE, .takes = OWN, .read = read_resize},
    {"-F", "--flip", NACT_FLIP, .takes = WORD, .missing = "-F requires horizontal|vertical",
     .words = axes, .invalid = "invalid flip"},
    {"-E", "--equalize", NACT_EQUALIZE, .takes = NOTHING},
    {"-B", "--balance", NACT_BALANCE, .takes = NOTHING},
    {"-C", "--circulate", NACT_CIRCULATE, .takes = WORD, .missing = "-C requires forward|backward",
     .words = turns, .invalid = "invalid circulate direction"},
    {"-c", "--close", NACT_CLOSE, .takes = NOTHING},
    {"-k", "--kill", NACT_KILL, .takes = NOTHING},
    {"-i", "--insert-slot", NACT_INSERT_SLOT, .takes = NOTHING},
    {NULL, "--split", NACT_SPLIT, .takes = OWN, .read = read_split},
    {NULL, "--override", NACT_OVERRIDE, .takes = OWN, .missing = "--override requires OPTION=VALUE",
     .read = read_override},
    {NULL, "--clear-override", NACT_CLEAR_OVERRIDE, .takes = OWN, .read = read_clear_override},
    {.long_name = NULL},
};

static const struct flag subspace_flags[] = {
    {"-f", "--focus", SACT_FOCUS, .takes = SELECTOR_OR_TARGET},
    {"-s", "--swap", SACT_SWAP, .takes = SELECTOR, .missing = "-s requires a selector"},
    {"-l", "--layout", SACT_LAYOUT, .takes = TEXT,
     .missing = "-l requires tree|monocle|columns|canvas|NAME|next|prev"},
    {"-v", "--pan", SACT_MOVE_VIEW, .takes = OWN, .read = read_pan},
    {NULL, "--add-spacer", SACT_ADD_SPACER, .takes = SELECTOR_OR_NONE},
    {.long_name = NULL},
};

static const struct flag monitor_flags[] = {
    {"-f", "--focus", MACT_FOCUS, .takes = SELECTOR_OR_NONE},
    {"-n", "--rename", MACT_RENAME, .takes = TEXT, .missing = "-n requires a name"},
    {NULL, "--mode", MACT_MODE, .takes = TEXT, .missing = "--mode requires WxH[@RATE[Hz]]"},
    {NULL, "--scale", MACT_SCALE, .takes = OWN, .missing = "--scale requires a factor",
     .read = read_scale},
    {NULL, "--position", MACT_POS, .takes = OWN, .missing = "--position requires X,Y",
     .read = read_place},
    {NULL, "--transform", MACT_TRANSFORM, .takes = OWN, .missing = "--transform requires a value",
     .read = read_transform},
    {NULL, "--vrr", MACT_VRR, .takes = WORD, .missing = "--vrr requires off, on or fullscreen",
     .words = ipc_vrr_settings},
    {NULL, "--enabled", MACT_ENABLED, .takes = WORD, .missing = "--enabled requires true or false",
     .words = booleans},
    {NULL, "--awake", MACT_AWAKE, .takes = WORD, .missing = "--awake requires true or false",
     .words = booleans},
    {NULL, "--primary", MACT_PRIMARY, .takes = NOTHING},
    {NULL, "--mirror", MACT_MIRROR, .takes = OWN,
     .missing = "--mirror requires a source monitor selector or off", .read = read_mirror},
    {NULL, "--zoom", MACT_ZOOM, .takes = OWN, .missing = zoom_usage, .read = read_zoom},
    {.long_name = NULL},
};

static const struct flag *find_flag(const struct flag *flags, const char *name) {
	for (const struct flag *flag = flags; flag->long_name != NULL; flag++) {
		if (strcmp(flag->long_name, name) == 0 ||
		    (flag->name != NULL && strcmp(flag->name, name) == 0)) {
			return flag;
		}
	}
	return NULL;
}

static bool read_argument(struct words *in, const struct flag *flag,
			  const struct ipc_selector *target, struct ipc_action *act) {
	const char *word = flag->missing != NULL ? take_word(in, flag->missing) : "";
	if (word == NULL) {
		return false;
	}
	switch (flag->takes) {
	case NOTHING:
		return true;
	case SELECTOR_OR_TARGET:
		act->sel = *target;
		/* fallthrough */
	case SELECTOR_OR_NONE:
		if (count_left(in) == 0 || in->argv[in->next][0] == '-') {
			return true;
		}
		word = in->argv[in->next++];
		return read_selector(in, word, &act->sel);
	case SELECTOR:
		return read_selector(in, word, &act->sel);
	case TEXT:
		return copy_word(in, word, act->str, sizeof(act->str));
	case WORD:
		if (ipc_value_of(flag->words, word, &act->ivalue)) {
			return true;
		}
		return flag->invalid != NULL ? fail(in, "%s '%s'", flag->invalid, word)
					     : fail(in, "%s", flag->missing);
	case OWN:
		return flag->read(in, word, act);
	}
	return false;
}

/* [SEL] FLAG... */
static bool parse_actions(struct words *in, const char *subject, const struct flag *flags,
			  int max_actions, struct ipc_action_command *out) {
	if (count_left(in) > 0 && in->argv[0][0] != '-' &&
	    !read_selector(in, in->argv[in->next++], &out->target)) {
		return false;
	}
	while (count_left(in) > 0) {
		if (out->action_count >= max_actions) {
			return fail(in, "too many %s actions", subject);
		}
		const char *name = in->argv[in->next++];
		const struct flag *flag = find_flag(flags, name);
		if (flag == NULL) {
			return fail(in, "unknown %s flag '%s'%s", subject, name,
				    ipc_renamed(subject, name));
		}
		struct ipc_action *act = &out->actions[out->action_count++];
		act->kind = flag->kind;
		if (!read_argument(in, flag, &out->target, act)) {
			return false;
		}
	}
	return out->action_count > 0 || fail(in, "%s requires a flag", subject);
}

/* --- the other subjects */
static bool parse_workspace(struct words *in, struct ipc_command *cmd) {
	struct ipc_action_command *out = &cmd->u.workspace;
	while (count_left(in) > 0) {
		const char *a = in->argv[in->next++];
		int kind;
		const char *missing = NULL;
		if (flag_is(a, "-f", "--focus")) {
			kind = WACT_FOCUS;
			missing = "-f requires a workspace NAME, next, prev or last";
		} else if (flag_is(a, "-a", "--show")) {
			kind = WACT_SHOW;
			missing = "-a requires a workspace NAME, next, prev or last";
		} else if (strcmp(a, "--close") == 0) {
			kind = WACT_CLOSE;
		} else if (strcmp(a, "--minimize") == 0) {
			kind = WACT_MINIMIZE;
		} else {
			return fail(in, "unknown workspace flag '%s'%s", a,
				    ipc_renamed("workspace", a));
		}
		const char *name = "";
		if (missing != NULL || (count_left(in) > 0 && in->argv[in->next][0] != '-')) {
			name = take_word(in, missing);
		}
		if (name == NULL) {
			return false;
		}
		if (out->action_count >= IPC_MAX_MONITOR_ACTIONS) {
			return fail(in, "too many workspace actions");
		}
		struct ipc_action *act = &out->actions[out->action_count++];
		act->kind = kind;
		if (!copy_word(in, name, act->str, sizeof(act->str))) {
			return false;
		}
	}
	return out->action_count > 0 || fail(in, "workspace requires a flag");
}

static bool take_selector(struct words *in, const char *missing, struct ipc_selector *sel) {
	const char *word = take_word(in, missing);
	return word != NULL && read_selector(in, word, sel);
}

static bool parse_query(struct words *in, struct ipc_command *cmd) {
	struct ipc_query_command *out = &cmd->u.query;
	while (count_left(in) > 0) {
		const char *a = in->argv[in->next++];
		bool ok = true;
		if (flag_is(a, "-T", "--tree")) {
			out->tree = true;
		} else if (strcmp(a, "--effects") == 0) {
			out->effects = true;
		} else if (strcmp(a, "--perf") == 0) {
			out->perf = true;
		} else if (strcmp(a, "--blur") == 0) {
			out->blur = true;
		} else if (strcmp(a, "--devices") == 0) {
			out->devices = true;
		} else if (strcmp(a, "--layer-surfaces") == 0) {
			out->layer_surfaces = true;
		} else if (strcmp(a, "-m") == 0) {
			out->has_m_sel = true;
			ok = take_selector(in, "-m requires a monitor selector", &out->m_sel);
		} else if (strcmp(a, "-w") == 0) {
			out->has_w_sel = true;
			ok = take_selector(in, "-w requires a workspace selector", &out->w_sel);
		} else if (strcmp(a, "-n") == 0) {
			out->has_n_sel = true;
			ok = take_selector(in, "-n requires a node selector", &out->n_sel);
		} else {
			return fail(in, "unknown query flag '%s'", a);
		}
		if (!ok) {
			return false;
		}
	}
	if (!out->tree && !out->effects && !out->perf && !out->blur && !out->devices &&
	    !out->layer_surfaces) {
		return fail(in, "query requires one of "
				"-T/--devices/--layer-surfaces/--effects/--perf/--blur");
	}
	return true;
}

/* The options are one text again. */
static bool join_options(struct words *in, char *dst, size_t dstlen) {
	size_t used = 0;
	for (int first = in->next; in->next < in->argc; in->next++) {
		size_t len = strlen(in->argv[in->next]);
		size_t sep = in->next > first ? 1 : 0;
		if (used + sep + len >= dstlen) {
			return fail(in, "rule options are too long (max %zu bytes)", dstlen - 1);
		}
		if (sep != 0) {
			dst[used++] = ' ';
		}
		memcpy(dst + used, in->argv[in->next], len + 1);
		used += len;
	}
	return true;
}

static bool check_options(struct words *in) {
	for (int i = in->next; i < in->argc; i++) {
		if (!check_option(in, in->argv[i])) {
			return false;
		}
	}
	return true;
}

static bool parse_rule(struct words *in, struct ipc_command *cmd) {
	struct ipc_rule_command *out = &cmd->u.rule;
	const char *a = take_word(in, "rule requires -a/-r/-l");
	if (a == NULL) {
		return false;
	}
	if (flag_is(a, "-a", "--add")) {
		out->verb = RULE_ADD;
		const char *pattern = take_word(in, "-a requires PATTERN [OPT...]");
		return pattern != NULL &&
		       copy_word(in, pattern, out->pattern, sizeof(out->pattern)) &&
		       check_options(in) &&
		       join_options(in, out->options_raw, sizeof(out->options_raw));
	}
	if (flag_is(a, "-r", "--remove")) {
		out->verb = RULE_REMOVE;
		const char *which = take_word(in, "-r requires INDEX|all");
		return which != NULL &&
		       copy_word(in, which, out->remove_arg, sizeof(out->remove_arg));
	}
	if (flag_is(a, "-l", "--list")) {
		out->verb = RULE_LIST;
		return true;
	}
	return fail(in, "unknown rule flag '%s'", a);
}

/* -i DEVICE, -m SEL or -w SEL before the key. */
static bool read_scope(struct words *in, struct ipc_config_command *out) {
	const char *flag = count_left(in) > 0 ? in->argv[in->next] : "";
	if (strcmp(flag, "-i") == 0) {
		in->next++;
		const char *device =
		    take_word(in, "-i requires the name of an input device or type:TYPE");
		if (device == NULL || !copy_word(in, device, out->device, sizeof(out->device))) {
			return false;
		}
		return device[0] != '\0' || fail(in, "the name of the input device is empty");
	}
	out->scope_is_monitor = strcmp(flag, "-m") == 0;
	if (!out->scope_is_monitor && strcmp(flag, "-w") != 0) {
		return true;
	}
	in->next++;
	out->has_scope = true;
	return take_selector(
	    in, out->scope_is_monitor ? "-m requires a selector" : "-w requires a selector",
	    &out->scope);
}

static bool parse_config(struct words *in, struct ipc_command *cmd) {
	struct ipc_config_command *out = &cmd->u.config;
	if (!read_scope(in, out)) {
		return false;
	}
	const char *key = take_word(in, "config requires a KEY");
	if (key == NULL || !copy_word(in, key, out->key, sizeof(out->key))) {
		return false;
	}
	out->has_value = count_left(in) > 0;
	return !out->has_value ||
	       copy_word(in, in->argv[in->next++], out->value, sizeof(out->value));
}

static bool read_label(struct words *in, char *label, size_t size) {
	const char *text = in->argv[in->next + 1];
	if (text[0] == '\0' || strlen(text) >= size) {
		return fail(in, "--label requires 1 to %zu bytes of text", size - 1);
	}
	snprintf(label, size, "%s", text);
	in->next += 2;
	return true;
}

/* [--label TEXT] [--while-locked] [--repeat-delay MS] [--repeat-interval MS] */
static bool read_bind_options(struct words *in, struct shale_bind_options *out) {
	*out = SHALE_BIND_OPTIONS_NONE;
	while (count_left(in) > 1 && strcmp(in->argv[in->next], "--") != 0) {
		const char *flag = in->argv[in->next];
		int *field;
		if (strcmp(flag, "--while-locked") == 0) {
			out->while_locked = true;
			in->next++;
			continue;
		}
		if (strcmp(flag, "--label") == 0) {
			if (!read_label(in, out->label, sizeof(out->label))) {
				return false;
			}
			continue;
		}
		if (strcmp(flag, "--repeat-delay") == 0) {
			field = &out->repeat_delay_ms;
		} else if (strcmp(flag, "--repeat-interval") == 0) {
			field = &out->repeat_interval_ms;
		} else {
			return true; /* the caller misses its -- */
		}
		const char *text = in->argv[in->next + 1];
		char *end = NULL;
		errno = 0;
		long ms = strtol(text, &end, 10);
		if (*text == '\0' || *end != '\0' || errno != 0 || ms < 0 || ms > INT_MAX) {
			return fail(in, "%s must be an integer of 0 or more", flag);
		}
		*field = (int)ms;
		in->next += 2;
	}
	return true;
}

static bool read_bind(struct words *in, struct ipc_wm_command *out) {
	static const char usage[] =
	    "--bind requires COMBO [--label TEXT] [--while-locked] [--repeat-delay MS] "
	    "[--repeat-interval MS] -- CMD...";
	if (count_left(in) < 3) {
		return fail(in, "%s", usage);
	}
	if (!copy_word(in, in->argv[in->next++], out->combo, sizeof(out->combo)) ||
	    !read_bind_options(in, &out->options)) {
		return false;
	}
	if (count_left(in) < 2 || strcmp(in->argv[in->next++], "--") != 0) {
		return fail(in, "%s", usage);
	}
	if (count_left(in) > SHALE_MAX_BIND_ARGS) {
		return fail(in, "--bind takes at most %d CMD arguments", SHALE_MAX_BIND_ARGS);
	}
	while (count_left(in) > 0) {
		if (!copy_word(in, in->argv[in->next++], out->command_argv[out->command_argc],
			       sizeof(out->command_argv[0]))) {
			return false;
		}
		out->command_argc++;
	}
	return true;
}

static const struct ipc_name map_targets[] = {{SHALE_MAP_TO_POINTER, "pointer"},
					      {SHALE_MAP_TO_WINDOW, "window"},
					      {SHALE_MAP_TO_CONFIG, "config"},
					      {0, NULL}};

static bool parse_wm(struct words *in, struct ipc_command *cmd) {
	struct ipc_wm_command *out = &cmd->u.wm;
	const char *a = take_word(in, "wm requires a flag");
	if (a == NULL) {
		return false;
	}
	if (strcmp(a, "-i") == 0) {
		const char *device =
		    take_word(in, "-i requires the name of an input device or type:TYPE");
		if (device == NULL || !copy_word(in, device, out->device, sizeof(out->device))) {
			return false;
		}
		if (device[0] == '\0') {
			return fail(in, "the name of the input device is empty");
		}
		a = take_word(in, "-i DEVICE goes before --map-position");
		if (a == NULL || strcmp(a, "--map-position") != 0) {
			return a != NULL &&
			       fail(in, "-i DEVICE goes with --map-position, not '%s'", a);
		}
	}
	if (flag_is(a, "-q", "--quit")) {
		out->verb = WM_QUIT;
		return true;
	}
	if (strcmp(a, "--bind") == 0) {
		out->verb = WM_BIND;
		return read_bind(in, out);
	}
	if (strcmp(a, "--unbind") == 0) {
		out->verb = WM_UNBIND;
		const char *combo = take_word(in, "--unbind requires a COMBO");
		return combo != NULL && copy_word(in, combo, out->arg, sizeof(out->arg));
	}
	if (strcmp(a, "--binds") == 0) {
		out->verb = WM_BINDS;
		return true;
	}
	if (strcmp(a, "--keyboard-layout") == 0) {
		out->verb = WM_KEYBOARD_LAYOUT;
		const char *name = take_word(in, "--keyboard-layout requires next|prev|NAME");
		return name != NULL && copy_word(in, name, out->arg, sizeof(out->arg));
	}
	if (strcmp(a, "--stay-awake") == 0) {
		out->verb = WM_STAY_AWAKE;
		const char *value = take_word(in, "--stay-awake requires on|off|toggle");
		return value != NULL &&
		       (ipc_value_of(switch_words, value, &out->value) ||
			fail(in, "--stay-awake requires on|off|toggle, not '%s'", value));
	}
	if (strcmp(a, "--map-position") == 0) {
		out->verb = WM_MAP_POSITION;
		const char *value = take_word(in, "--map-position requires pointer|window|config");
		return value != NULL &&
		       (ipc_value_of(map_targets, value, &out->value) ||
			fail(in, "--map-position requires pointer|window|config, not '%s'", value));
	}
	return fail(in, "unknown wm flag '%s'", a);
}

/* [--style STYLE] [--filter FILTER] [--reverse] */
static bool read_overview_options(struct words *in, struct ipc_overview_command *out) {
	while (count_left(in) > 0) {
		const char *flag = in->argv[in->next++];
		char *dest = out->style;
		size_t destlen = sizeof(out->style);
		if (strcmp(flag, "--reverse") == 0) {
			out->reverse = true;
			continue;
		}
		if (strcmp(flag, "--filter") == 0) {
			dest = out->filter;
			destlen = sizeof(out->filter);
		} else if (strcmp(flag, "--style") != 0) {
			return fail(in, "unknown overview flag '%s'%s", flag,
				    ipc_renamed("overview", flag));
		}
		if (count_left(in) == 0) {
			return fail(in, "%s requires a value", flag);
		}
		if (!copy_word(in, in->argv[in->next++], dest, destlen)) {
			return false;
		}
	}
	return true;
}

static bool parse_overview(struct words *in, struct ipc_command *cmd) {
	struct ipc_overview_command *out = &cmd->u.overview;
	out->verb = OVERVIEW_TOGGLE;
	if (count_left(in) == 0 || in->argv[0][0] == '-') {
		return read_overview_options(in, out);
	}
	const char *verb = in->argv[in->next++];
	bool selects = strcmp(verb, "select") == 0;
	if (selects || strcmp(verb, "search") == 0) {
		if (count_left(in) != 1) {
			return fail(in, "overview %s takes one value", verb);
		}
		out->verb = selects ? OVERVIEW_SELECT : OVERVIEW_SEARCH;
		const char *value = in->argv[in->next++];
		return selects ? read_selector(in, value, &out->target)
			       : copy_word(in, value, out->search, sizeof(out->search));
	}
	if (strcmp(verb, "open") == 0) {
		out->verb = OVERVIEW_OPEN;
	} else if (strcmp(verb, "close") == 0) {
		out->verb = OVERVIEW_CLOSE;
	} else if (strcmp(verb, "toggle") != 0) {
		return fail(in, "unknown overview verb '%s'", verb);
	}
	return read_overview_options(in, out);
}

static bool parse_scratchpad(struct words *in, struct ipc_command *cmd) {
	struct ipc_scratchpad_command *out = &cmd->u.scratchpad;
	const char *verb = take_word(in, "scratchpad requires a verb");
	if (verb == NULL) {
		return false;
	}
	if (strcmp(verb, "toggle") == 0) {
		out->verb = SCRATCH_TOGGLE;
		out->last = count_left(in) > 0 && strcmp(in->argv[in->next], "last") == 0;
		in->next += out->last;
	} else if (strcmp(verb, "hide") == 0) {
		out->verb = SCRATCH_HIDE;
	} else if (strcmp(verb, "move") == 0) {
		out->verb = SCRATCH_MOVE;
	} else if (strcmp(verb, "cycle") == 0) {
		out->verb = SCRATCH_CYCLE;
		return true;
	} else {
		return fail(in, "unknown scratchpad verb '%s'", verb);
	}
	out->has_profile = count_left(in) > 0 && !out->last;
	return !out->has_profile ||
	       copy_word(in, in->argv[in->next++], out->profile, sizeof(out->profile));
}

static bool parse_lua(struct words *in, struct ipc_command *cmd) {
	const char *name = take_word(in, "lua needs the NAME of a command");
	cmd->u.lua = (struct ipc_lua_command){name, in->argv + in->next, count_left(in)};
	in->next = in->argc;
	return name != NULL;
}

/* A subject has the flags of its actions, or a parser. */
static const struct {
	const char *name;
	enum ipc_subject subject;
	const struct flag *flags;
	int max_actions;
	bool (*parse)(struct words *in, struct ipc_command *cmd);
} subjects[] = {
    {"node", SUBJ_NODE, .flags = node_flags, .max_actions = IPC_MAX_ACTIONS},
    {"subspace", SUBJ_SUBSPACE, .flags = subspace_flags, .max_actions = IPC_MAX_MONITOR_ACTIONS},
    {"monitor", SUBJ_MONITOR, .flags = monitor_flags, .max_actions = IPC_MAX_MONITOR_ACTIONS},
    {"workspace", SUBJ_WORKSPACE, .parse = parse_workspace},
    {"query", SUBJ_QUERY, .parse = parse_query},
    {"rule", SUBJ_RULE, .parse = parse_rule},
    {"config", SUBJ_CONFIG, .parse = parse_config},
    {"wm", SUBJ_WM, .parse = parse_wm},
    {"overview", SUBJ_OVERVIEW, .parse = parse_overview},
    {"scratchpad", SUBJ_SCRATCHPAD, .parse = parse_scratchpad},
    {"lua", SUBJ_LUA, .parse = parse_lua},
};

bool ipc_parse(int argc, char **argv, struct ipc_command *out, char *errbuf, size_t errbuf_len) {
	memset(out, 0, sizeof(*out));
	struct words in = {.argc = argc - 1, .argv = argv + 1, .err = errbuf, .errlen = errbuf_len};
	if (argc < 1) {
		return fail(&in, "empty command");
	}
	for (size_t i = 0; i < sizeof(subjects) / sizeof(subjects[0]); i++) {
		if (strcmp(argv[0], subjects[i].name) != 0) {
			continue;
		}
		out->subject = subjects[i].subject;
		/* node, subspace and monitor have the same struct in the union. */
		bool parsed = subjects[i].flags != NULL
				  ? parse_actions(&in, subjects[i].name, subjects[i].flags,
						  subjects[i].max_actions, &out->u.node)
				  : subjects[i].parse(&in, out);
		return parsed && (count_left(&in) == 0 ||
				  fail(&in, "unexpected trailing arguments to %s", argv[0]));
	}
	return fail(&in, "unknown subject '%s'", argv[0]);
}
