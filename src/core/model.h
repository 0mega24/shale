// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_CORE_MODEL_H
#define SHALE_CORE_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The window model: which monitors, workspaces, subspaces and windows exist (stored), and where
 * each one is now (calculated, in shale_model.now). Every command below updates `now` before it
 * returns. A command returns false, or id 0, when it changed nothing. */

/* The low 16 bits are the row, the 14 above them count the reuses of that row. 0 is no object. An
 * id of a removed object finds nothing. The top two bits tell a node from the rest, so a window and
 * a node never have the same id. */
typedef uint32_t shale_id;

enum {
	SHALE_ROWS_MAX = 65536, /* per table */
	SHALE_ROW_REUSES_MAX = 0x3fff,
	SHALE_NAME_SIZE = 64,	   /* 63 bytes and the end */
	SHALE_IDENTITY_SIZE = 256, /* 255 bytes and the end */
	SHALE_PREFERENCES_MAX = 4, /* monitors that one subspace names */
	SHALE_SHARES_MAX = 64,	   /* windows that keep a share in a layout of the config */
};

/* Clockwise, so that a rotation is an addition. */
enum shale_direction { SHALE_NORTH, SHALE_EAST, SHALE_SOUTH, SHALE_WEST };

enum shale_axis { SHALE_TOP_BOTTOM, SHALE_LEFT_RIGHT };

/* Tiled: fills its cell. Pseudo-tiled: keeps its own size in the middle of its cell. Floating: has
 * a box, and can keep a cell as its place in the tree. Scratch: in no subspace, and visible above
 * all other windows exactly while it or a dialog of it has the focus. */
enum shale_window_state {
	SHALE_WINDOW_TILED,
	SHALE_WINDOW_PSEUDO_TILED,
	SHALE_WINDOW_FLOATING,
	SHALE_WINDOW_SCRATCHPAD,
};

/* Tree: each tiled window has its cell. Monocle: the newest focused one fills the subspace, and the
 * others are not visible. Columns: the children of the top split are columns in a row that can be
 * wider than the subspace. The column of the newest focused window is in view, and one that is all
 * out of view is not visible. Custom: the config has a function that gives each tiled window its
 * box. The tree below keeps their order, and shows while the function has no answer. Canvas: each
 * window has a spot on a plane without an end, and the subspace shows a part of it. The newest
 * focused window is in view, until the user moves the view. */
enum shale_subspace_layout {
	SHALE_LAYOUT_TREE,
	SHALE_LAYOUT_MONOCLE,
	SHALE_LAYOUT_COLUMNS,
	SHALE_LAYOUT_CUSTOM,
	SHALE_LAYOUT_CANVAS,
};

struct shale_box {
	int x, y, width, height;
};

/* A place on a canvas, as shares of the view. */
struct shale_spot {
	double x, y, width, height;
};

struct shale_table {
	void *rows; /* each row starts with its id; 0 = free */
	uint16_t *generations;
	uint32_t count, capacity;
	uint32_t first_free; /* no row before this one is free */
	shale_id kind;	     /* the top bits of each id */
	size_t row_size;
};

struct shale_monitor {
	shale_id id;
	bool connected;
	bool external;
	bool by_connector; /* another one has the same identity */
	char identity[SHALE_IDENTITY_SIZE];
	char connector[SHALE_NAME_SIZE];
	char key[SHALE_NAME_SIZE];  /* what config lines name it by; no other one has it */
	char name[SHALE_NAME_SIZE]; /* from the user; empty = it goes by its connector */
	struct shale_box box;	    /* all of it, for fullscreen windows */
	struct shale_box area;	    /* what bars leave free */
	uint64_t focused;	    /* model clock */
};

/* A monitor showed a workspace. The newest one that has a subspace there is shown. */
struct shale_shown_workspace {
	shale_id id, monitor, workspace;
	uint64_t shown; /* model clock */
};

struct shale_workspace {
	shale_id id;
	char name[SHALE_NAME_SIZE];
};

/* What the config can set for one subspace. */
struct shale_subspace_settings {
	int min_width, min_height;
	double min_width_ratio, min_height_ratio; /* of the subspace; the larger minimum counts */
	double column_width;			  /* columns: share of the subspace; 0 = a half */
	double canvas_width, canvas_height;	  /* of a new window, shares; 0 = a half, and all */
	bool
	    free_placement; /* canvas: a drop stays where it is, and not at a side of another one */

	/* Scroll, canvas: pixels at its left and right side without a window. In canvas also at
	 * the top and the bottom. */
	int row_inset;

	enum shale_subspace_layout layout;   /* when it changes, the subspace takes it */
	char custom_layout[SHALE_NAME_SIZE]; /* the name of that layout, else empty */
	bool spans; /* the monitors of its workspace are one for the user */
	bool tabs;  /* windows can share a cell. When it ends, each one gets a cell of its own */
	bool opens_beside_tabs; /* a new window does not join the tabs that have the focus */
};

/* What a subspace knows of its place in a row: nothing that is still true, or what its monitor
 * showed last, there with the newest window, or where the user holds it. The highest one counts. */
enum shale_kept { SHALE_KEPT_OLD, SHALE_KEPT_SHOWN, SHALE_KEPT_NEWEST, SHALE_KEPT_HELD };

/* What a subspace knows of the plane of a canvas. The spots of its windows are on it. */
struct shale_plane {
	uint64_t id; /* those of one canvas over several monitors have the same. 0 = none yet */
	double x, y; /* where it begins, from the corner of the view of its own monitor, shares */
	int width, height; /* of what the shares are exact for */
	enum shale_kept kept;
	shale_id monitor; /* that showed it, 0 = none */
	shale_id rests;	  /* as in a row */
	bool left;	  /* it had another layout, and others can have a spot of its windows */
};

/* A layout can be larger than its subspace, which then shows a part of it. What has this cell, in
 * columns a column, has its left side at x, a share of the subspace. It moves from there as far as
 * it must. While `rests` is the newest window, it is enough that it is partly in view. A row over
 * several monitors then does not move at all. */
struct shale_pan {
	shale_id cell, rests;
	double x;
	enum shale_kept kept;
	shale_id monitor; /* that showed its part of the row, 0 = none */
	int rank;	  /* in a row over several monitors, while one of them is away */
	int view_width;	  /* of the view that the share is exact for */

	/* Where it was last, in pixels of a view this wide: the share can be rounded there, and
	 * each monitor of a row must give the same place. */
	int at, at_width;
};

struct shale_subspace {
	shale_id id, workspace;
	shale_id root; /* node */
	shale_id cell; /* where the last window came or had the focus, or what the user chose */
	shale_id chosen_space; /* the user chose the preselected space of this cell */

	struct shale_pan pan;
	struct shale_plane plane;
	shale_id own_monitor;  /* from an "each" line: this monitor comes before the preferences */
	shale_id last_monitor; /* where the user opened it: for "any", or on an unlisted monitor */
	uint32_t order;	       /* as in the config */
	bool dropped;	       /* the config does not have it any more */
	enum shale_subspace_layout layout;
	char custom_layout[SHALE_NAME_SIZE]; /* the last one that placed its windows */

	/* Function: what a resize made of the first windows in the order of the tree, first of the
	 * width and then of the height. 0 = nobody changed it, as 1. */
	double shares[2][SHALE_SHARES_MAX];

	struct shale_subspace_settings settings;
	int preference_count;
	char key[SHALE_NAME_SIZE];
	char preferences[SHALE_PREFERENCES_MAX][SHALE_NAME_SIZE]; /* monitor keys, best first */
};

struct shale_window {
	shale_id id;
	shale_id subspace; /* 0 = scratchpad */
	shale_id node; /* its cell. A window that floats keeps the cell as its place in the tree */
	int rank;      /* tabs: the windows of one cell are in this order. No two have the same */
	enum shale_window_state state;
	shale_id parent; /* the window that it is a dialog of */
	bool minimized;	 /* not visible until the user focuses it. It keeps its cell */
	bool sticky;	 /* while it floats: visible on every workspace of its monitor */
	uint64_t
	    fullscreen;	    /* model clock; 0 = no. It returns to the state, the cell and the box */
	uint64_t maximized; /* the same. It fills the area of its monitor and keeps its place */
	shale_id filled_monitor; /* a row can move on, and it stays there */
	struct shale_box box;	 /* floating, relative to the monitor; width 0 = default */
	int box_monitor_width, box_monitor_height; /* the monitor size it was set on */
	bool snapped; /* while it floats: it fills this half of its monitor and keeps its box */
	enum shale_direction snapped_side;
	uint64_t opened, focused; /* model clock */
	double width;		  /* of its column, on the way from one cell to the next one */
	struct shale_spot spot;	  /* canvas; width 0 = none. It keeps it in the other layouts */
};

/* A split with two or more children, a cell with windows, or an empty cell. The windows of one cell
 * are tabs: `window` is the one that shows, the newest focused one of them. */
struct shale_node {
	shale_id id, parent, window;
	shale_id first;	 /* child: the left one, or the one at the top. 0 = not a split */
	shale_id next;	 /* the child of the same split after this one */
	double share;	 /* of the space of its split. Those of all its children together are 1 */
	double width;	 /* columns: of one, as a share of the subspace. 0 = the default */
	bool top_bottom; /* the children are one above the other, not side by side */
	bool waits; /* empty cell: the next window that opens takes it. Otherwise it stays empty */
	bool preselected;
	enum shale_direction preselect_direction;
	double preselect_ratio; /* share of the first one of the cell and the space */
	uint64_t made;		/* model clock */
};

/* What the user sees of a subspace and can name in a command. A window has the id of the window,
 * and the others have that of their node. The preselected space of a cell, and the split that this
 * space makes, have an id of their own, which goes with the preselection. */
enum shale_node_ref_kind {
	SHALE_NODE_REF_WINDOW,
	SHALE_NODE_REF_EMPTY,
	SHALE_NODE_REF_PRESELECTION,
	SHALE_NODE_REF_SPLIT
};
struct shale_node_ref {
	shale_id id;	 /* 0 = none */
	shale_id node;	 /* of a space: the cell that keeps it. 0 = a window outside the tree */
	shale_id window; /* 0 = not a window */
	enum shale_node_ref_kind kind;
};

struct shale_monitor_place {
	shale_id workspace;
	shale_id cover; /* the fullscreen window in front. Its dialogs are above it */
	bool filled;	/* by a maximized tile */

	/* Where a window goes that is sent here. While the monitor is away it is one that waits for
	 * it. 0 = the monitor is blank, or away and nothing waits. */
	shale_id subspace;

	shale_id next_focus; /* the window that gets the focus with it. 0 = none, or it has it */
};

/* With layout.span one row of columns or one canvas goes over the monitors of its workspace, and
 * each of its subspaces has the same values here. Alone it is over one. `along` is the way from the
 * left side of the first monitor that shows it, as if the next one began where that one ends. */
struct shale_span_place {
	shale_id lead;	  /* the subspace that stands for all of them */
	shale_id monitor; /* its own; while all of them are away, the one that it waits for */
	bool visible;	  /* a monitor shows it, maybe not its own */
	int unit; /* the width of a column, or of a window on a canvas, is a share of this */
	int from; /* along: where the part of its own monitor begins */
	struct shale_box all, view; /* the row, only for columns, and what is in view, along */
};

struct shale_subspace_place {
	shale_id monitor; /* 0 = parked */
	int preference;	  /* 0 = its best choice; higher is further down its list */
	bool visible;
	bool takes_space; /* false: other subspaces share the monitor, and this one has no tile */
	bool arranged;	  /* the function of the layout gave the boxes, not the tree */
	shale_id monocle; /* the window that monocle shows */
	int origin_x, origin_y; /* canvas: where its plane begins, along */
	struct shale_span_place span;
	struct shale_box area;
};

struct shale_window_place {
	shale_id monitor;
	bool visible;
	bool covered;	/* visible, but below a fullscreen window */
	bool maximized; /* false also while another tile there is newer */
	bool behind;	/* a tile that a maximized one or a cell with tabs hides */
	struct shale_box box;
};

struct shale_node_place {
	struct shale_box box;
	struct shale_box preselection;
	struct shale_box content; /* of a cell: its box without the preselected space */
	int cells; /* cells with space in or below this node: tiled windows and empty cells */
	int along; /* of a column or a window on a canvas, as these: its left side */
	bool in_view;
	shale_id monitor; /* out of view: the one that is nearest to it */
};

/* Where everything is. The arrays are indexed with shale_id_row(). Gaps and borders are not in the
 * boxes. A parked subspace has the boxes of an imaginary monitor. */
struct shale_arrangement {
	struct shale_monitor_place *monitors;
	struct shale_subspace_place *subspaces;
	struct shale_window_place *windows;
	struct shale_node_place *nodes;
	uint32_t monitor_count, subspace_count, window_count, node_count;
	shale_id focus, focus_monitor;
	shale_id focus_subspace; /* where a new window opens */
};

/* One line of the config: a subspace for a workspace. The preferences are monitor keys, best
 * first, and "any" is any monitor. With "any" first, the subspace opens on the focused monitor when
 * it is first used, and stays there. A monitor that no line lists is blank until the user opens a
 * workspace there. When only such monitors are connected, all lines act as if they end with "any".
 */
struct shale_workspace_line {
	const char *key; /* finds the subspace again on a reload */
	const char *workspace;
	const char *preferences[SHALE_PREFERENCES_MAX]; /* up to the first NULL */
	bool each_external; /* one for each external monitor that no line names, on that monitor */
};

/* A window that a function of the config places. */
struct shale_tile {
	shale_id window;
	double shares[2]; /* of the width and of the height; 1 = as the function likes it */
};

struct shale_layout_question {
	shale_id subspace;
	const char *custom_layout;
	int width, height, count;
	const struct shale_tile *tiles; /* in the order of the tree */
};

/* Writes a box for each tile, from the corner of the subspace. They are inside it and do not
 * overlap. False: there is no answer. The same question gets the same answer. */
typedef bool (*shale_arrange_fn)(void *data, const struct shale_layout_question *question,
				 struct shale_box *boxes);

struct shale_model {
	struct shale_table monitors, views, workspaces, subspaces, windows, nodes;
	struct shale_rule *rules; /* the config lines */
	uint32_t rule_count;
	double split_ratio;	  /* of the first of two parts */
	shale_arrange_fn arrange; /* NULL = no layout has a function */
	void *arrange_data;
	uint64_t clock;
	shale_id primary; /* monitor: the first choice for "any", and for the focus at the start */
	shale_id focus;	  /* 0 = the newest focused monitor decides */
	bool focus_covered;	 /* the user focused it below a fullscreen window */
	shale_id focus_subspace; /* its windows come before those of one beside it */
	bool focus_empty;	 /* the user focused this subspace, which has no window */
	struct shale_arrangement now;
};

/* What an output reports. */
struct shale_display {
	const char *identity, *connector;
	struct shale_box box;
	struct shale_box area; /* inside the box: the part that bars leave free */
	bool external;	       /* not the panel of a laptop */
};

/* A window that opens. With all fields 0 it is a tiled one in the focused subspace. */
struct shale_opening {
	shale_id subspace; /* 0 = the one of a visible parent, else the focused one */
	shale_id parent;
	enum shale_window_state state;
	bool minimized;
	bool leaves_focus; /* the window with the focus keeps it */
};

static inline uint32_t shale_id_row(shale_id id) { return id & 0xffff; }

/* The kinds of ids, in the top bits. */
#define SHALE_KIND_NODE 0x80000000U
#define SHALE_KIND_SPACE 0xc0000000U
#define SHALE_KIND_SPACE_SPLIT 0x40000000U
#define SHALE_KIND_MASK 0xc0000000U

/* These two are inline because one calculation calls them thousands of times. */
static inline void *shale_table_find(const struct shale_table *table, shale_id id) {
	if (id == 0 || shale_id_row(id) >= table->count) {
		return NULL;
	}
	void *row = (char *)table->rows + shale_id_row(id) * table->row_size;
	return *(const shale_id *)row == id ? row : NULL;
}

static inline void *shale_table_next(const struct shale_table *table, const void *row) {
	char *next = table->rows;
	if (next == NULL) {
		return NULL;
	}
	const char *end = next + table->count * table->row_size;
	if (row != NULL) {
		next += (const char *)row - next + (ptrdiff_t)table->row_size;
	}
	for (; next < end; next += table->row_size) {
		void *candidate = next;
		if (*(const shale_id *)candidate != 0) {
			return candidate;
		}
	}
	return NULL;
}

/* The body must not add rows to the table: that can move them. */
/* NOLINTBEGIN(bugprone-macro-parentheses): a type cannot have parentheses. */
#define shale_for_each(type, row, table)                                                           \
	for (type *row = shale_table_next(table, NULL); (row) != NULL;                             \
	     (row) = shale_table_next(table, row))
/* NOLINTEND(bugprone-macro-parentheses) */

static inline struct shale_monitor *shale_monitor_find(const struct shale_model *model,
						       shale_id id) {
	return shale_table_find(&model->monitors, id);
}

static inline const char *shale_monitor_name(const struct shale_monitor *monitor) {
	return monitor->name[0] != '\0' ? monitor->name : monitor->connector;
}

static inline struct shale_workspace *shale_workspace_find(const struct shale_model *model,
							   shale_id id) {
	return shale_table_find(&model->workspaces, id);
}

static inline struct shale_subspace *shale_subspace_find(const struct shale_model *model,
							 shale_id id) {
	return shale_table_find(&model->subspaces, id);
}

static inline struct shale_window *shale_window_find(const struct shale_model *model, shale_id id) {
	return shale_table_find(&model->windows, id);
}

static inline struct shale_node *shale_node_find(const struct shale_model *model, shale_id id) {
	return shale_table_find(&model->nodes, id);
}

static inline bool shale_subspace_is_any(const struct shale_subspace *subspace) {
	return subspace->own_monitor == 0 && strcmp(subspace->preferences[0], "any") == 0;
}

/* Nobody used it so far, so it is on no monitor. */
static inline bool shale_subspace_is_unopened(const struct shale_subspace *subspace) {
	return subspace->last_monitor == 0 && shale_subspace_is_any(subspace);
}

void shale_model_init(struct shale_model *model);
void shale_model_finish(struct shale_model *model);
/* The functions of the config changed. NULL: it has none. */
void shale_model_set_arrange(struct shale_model *model, shale_arrange_fn arrange, void *data);
/* A command that can move the focus calls this first and last. It stores the focus that the user
 * sees, so that later steps start from it. A plug or an unplug does not: the old focus returns,
 * unless the caller stores the one in between. */
void shale_model_store_focus(struct shale_model *model);

/* A display that was here before gets its old monitor back, on any connector. */
shale_id shale_monitor_connect(struct shale_model *model, struct shale_display display);
bool shale_monitor_disconnect(struct shale_model *model, shale_id id);
/* The preferences of the config lines are such keys. */
bool shale_monitor_set_key(struct shale_model *model, shale_id id, const char *key);
/* Empty takes the name away. False: it is too long, and the monitor keeps the old one. */
bool shale_monitor_set_name(struct shale_model *model, shale_id id, const char *name);
bool shale_monitor_set_area(struct shale_model *model, shale_id id, struct shale_box area);
bool shale_monitor_focus(struct shale_model *model, shale_id id);
/* The connected monitor that had the focus before the focused one, or 0. */
shale_id shale_monitor_find_last(const struct shale_model *model);
/* It is kept while the monitor is away. 0 = none. */
bool shale_monitor_set_primary(struct shale_model *model, shale_id id);
/* All monitors by the top and then the left side of their box, also those that are away. After 0
 * comes the first one, or the last one on the way back. */
shale_id shale_monitor_next(const struct shale_model *model, shale_id after, bool forward);
shale_id shale_monitor_find_toward(const struct shale_model *model, shale_id from,
				   enum shale_direction direction);

/* The first config, or a reload. A subspace keeps its windows as long as its key is there. The
 * windows of a dropped one move to the first subspace of its workspace, or of the workspace before
 * it. False: a line is wrong, and nothing changed. */
bool shale_model_configure(struct shale_model *model, const struct shale_workspace_line *rules,
			   uint32_t count);

/* Shows it where it is. When the focused monitor is one that no line lists, a hidden workspace
 * opens there and stays. */
bool shale_workspace_show(struct shale_model *model, shale_id id);
/* The focused monitor shows a hidden workspace when it is blank and no line lists it. */
void shale_workspace_fill_blank(struct shale_model *model);

/* An unopened subspace opens on the focused monitor. Each command that uses a subspace calls this.
 */
void shale_subspace_open(struct shale_model *model, shale_id id);
/* The subspace of a workspace that is on the monitor, else one that is on another monitor, else a
 * parked one. Workspace 0 means all of them. */
shale_id shale_subspace_find_for(const struct shale_model *model,
				 const struct shale_arrangement *arrangement, shale_id workspace,
				 shale_id monitor);
/* The user goes to this subspace, which shows then: to its newest window, or to none when it is
 * empty. */
bool shale_subspace_focus(struct shale_model *model, shale_id id);
/* The monitor that the subspace goes back to, also while that is away. 0 = it was never here, or
 * nobody opened the subspace so far. */
shale_id shale_subspace_find_home(const struct shale_model *model, shale_id id);
/* Those that are on the monitor, or wait for it: first its own ones and then the guests, each in
 * the order of the config. After 0 comes the first one, or the last one on the way back. Monitor 0
 * has those that are nowhere and have no home. */
shale_id shale_subspace_next_on(const struct shale_model *model, shale_id monitor, shale_id after,
				bool forward);
/* The subspace that had the focus before `focused`, or 0. Those of one workspace count as one, and
 * a parked one does not count. */
shale_id shale_subspace_find_last(const struct shale_model *model, shale_id focused);
/* Both are one for the user: the same one, or two of a workspace that spans its monitors. */
bool shale_subspace_spans_to(const struct shale_model *model, shale_id from, shale_id to);
/* Where a tile goes that would open in this subspace. When its workspace spans its monitors and
 * this one has a tile, that is the nearest monitor without one, in the order of the config. The
 * user must see a window on that monitor: is_seen says so. */
typedef bool (*shale_seen_fn)(const void *data, shale_id monitor);
shale_id shale_subspace_find_for_tile(const struct shale_model *model, shale_id id,
				      shale_seen_fn is_seen, const void *data);
bool shale_subspace_swap(struct shale_model *model, shale_id first, shale_id second);
/* False also for two with one row or one canvas, when what the user sees would stay as it is. */
bool shale_subspace_can_swap(const struct shale_model *model, shale_id first, shale_id second);
/* Those that span the monitors of the workspace with it get it too. The function is the name of a
 * layout of the config, else NULL. */
bool shale_subspace_set_layout(struct shale_model *model, shale_id id,
			       enum shale_subspace_layout layout, const char *custom_layout);
/* Resolves model->now. All functions that change something do it at their end, but for the next
 * one. It adds no row to a table, so a pointer to one stays. */
void shale_model_update(struct shale_model *model);
/* shale_model_take_settings must follow, once for all subspaces: else the parts of a row differ for
 * a moment. */
bool shale_subspace_set_settings(struct shale_model *model, shale_id id,
				 struct shale_subspace_settings settings);
/* After the user changed the monitors, not for an unplug or a replug: canvases that are beside each
 * other now become one. It stores nothing else, so a change there and back moves no window. False:
 * no canvas changed. */
bool shale_model_take_monitors(struct shale_model *model);
/* An update, and where tabs are off now each window gets a cell of its own. */
void shale_model_take_settings(struct shale_model *model);
bool shale_subspace_rotate_windows(struct shale_model *model, shale_id id, bool forward);
/* The box that the next tiled window would get. False: it would float. */
bool shale_subspace_find_next_box(const struct shale_model *model, shale_id id,
				  struct shale_box *box);

/* The window takes the focus in the focused subspace, except below a fullscreen window that is not
 * its parent, or as a scratchpad window. A tiled one floats when no cell has room for two. On a
 * monitor that shows no workspace, a hidden one opens for it. */
shale_id shale_window_open(struct shale_model *model, struct shale_opening opening);
/* The parent of a dialog gets the focus back. */
bool shale_window_close(struct shale_model *model, shale_id id);
/* This also shows a minimized window, a hidden workspace or a scratchpad window. */
bool shale_window_focus(struct shale_model *model, shale_id id);
/* The same, but in columns the row stays where it is while a part of the window is in view. */
bool shale_window_focus_in_place(struct shale_model *model, shale_id id);
/* The window that had the focus last before a clock value; 0 = from the newest one on. A scratch
 * window does not count. NULL: none. */
const struct shale_window *shale_window_find_before(const struct shale_model *model,
						    uint64_t clock);
/* 0 = none. False: the parent is a dialog of the window. */
bool shale_window_set_parent(struct shale_model *model, shale_id id, shale_id parent);
bool shale_window_set_minimized(struct shale_model *model, shale_id id, bool minimized);
bool shale_window_hide_scratchpad(struct shale_model *model, shale_id id);
/* Ends fullscreen. A scratchpad window goes to the focused subspace and takes the focus. */
bool shale_window_set_state(struct shale_model *model, shale_id id, enum shale_window_state state);
/* It becomes a tile of that subspace, as a new window that leaves the focus where it is. */
bool shale_window_leave_scratchpad(struct shale_model *model, shale_id id, shale_id subspace);
bool shale_window_set_fullscreen(struct shale_model *model, shale_id id, bool fullscreen);
/* A tile keeps its cell, its column and its spot. The other tiles there are not visible until the
 * user focuses one of them, which ends it. */
bool shale_window_set_maximized(struct shale_model *model, shale_id id, bool maximized);
/* Undoes the end of it, when nothing else has changed since: on the same monitor, no newer than
 * before. */
void shale_window_restore_maximized(struct shale_model *model, const struct shale_window *before);
/* A tiled window floats from then on. A window that comes from the scratchpad as a tile is sticky
 * again when it floats. */
bool shale_window_set_sticky(struct shale_model *model, shale_id id, bool sticky);
/* A floating window. Another box, size or state ends it, but not fullscreen. */
bool shale_window_set_snapped(struct shale_model *model, shale_id id, bool snapped,
			      enum shale_direction side);
struct shale_box shale_box_half(struct shale_box area, enum shale_direction side);
/* The box of a floating window, in the coordinates of the monitors. A pseudo-tiled one takes the
 * size. While its monitor is away it is the box there. */
bool shale_window_set_box(struct shale_model *model, shale_id id, struct shale_box box);
/* The box that it had when `was` was copied, or none, and the half. */
bool shale_window_restore_box(struct shale_model *model, const struct shale_window *was);
/* The client chose another size: the middle stays. Of a window that waits on another monitor this
 * is the size at home too. */
bool shale_window_set_size(struct shale_model *model, shale_id id, int width, int height);
bool shale_window_move_to_subspace(struct shale_model *model, shale_id id, shale_id subspace);
/* Where the user sees it: for a sticky window whose subspace is hidden, one that its monitor shows.
 * 0: a scratchpad window. */
shale_id shale_window_find_subspace(const struct shale_model *model, shale_id id);
/* Next to a tiled window, on that side of it. */
bool shale_window_move_beside(struct shale_model *model, shale_id id, shale_id target,
			      enum shale_direction side);
/* False also when it is there already, or when the target has no room for two. */
bool shale_window_can_move_beside(const struct shale_model *model, shale_id id, shale_id target,
				  enum shale_direction side);
/* Next to a cell: in its preselected space, or on its longer side. A tab leaves its own cell so. */
bool shale_window_move_next_to(struct shale_model *model, shale_id id, shale_id cell);
/* Into the cell of the target, or to another place in its own row of tabs. The place counts from 0;
 * -1 = after the target. False also when it is there already, or without tabs in that subspace. */
bool shale_window_move_to_tabs(struct shale_model *model, shale_id id, shale_id target, int place);
/* The tabs of a cell from left to right, without the minimized ones. After 0 comes the first one,
 * or the last one on the way back. 0 = there is none. */
shale_id shale_node_next_tab(const struct shale_model *model, shale_id cell, shale_id after,
			     bool forward);
/* Two or more. */
bool shale_node_has_tabs(const struct shale_model *model, shale_id cell);
bool shale_window_move_toward(struct shale_model *model, shale_id id,
			      enum shale_direction direction);
/* The middle of the box is on that side of the other one. */
bool shale_box_is_toward(struct shale_box from, enum shale_direction direction,
			 struct shale_box to);
/* a comes before b on the way: first one beside `from`, then the one with the nearer middle. */
bool shale_box_is_nearer(struct shale_box from, enum shale_direction direction, struct shale_box a,
			 struct shale_box b);
/* What a tiled window meets on its way in a direction: a tiled window, or a monitor without one. */
struct shale_target {
	shale_id window, monitor;
};
struct shale_target shale_window_find_target(const struct shale_model *model, shale_id id,
					     enum shale_direction direction);

/* The leaves of the tree as the user sees it: tiled windows, empty cells and preselected spaces.
 * Those of one cell come in the order of their tabs.
 * After 0 comes the first one, and after the last one a part with the id 0. */
struct shale_node_ref shale_subspace_next_part(const struct shale_model *model, shale_id subspace,
					       shale_id after);
/* Also a window outside the tree, and a split. */
struct shale_node_ref shale_node_ref_find(const struct shale_model *model, shale_id id);
/* The tree of the subspace as the user sees it: a split, its only cell, or none. */
struct shale_node_ref shale_subspace_find_root(const struct shale_model *model, shale_id subspace);
/* The children of a split that show, from 0. After the last one comes a part with the id 0. */
struct shale_node_ref shale_node_ref_find_child(const struct shale_model *model,
						struct shale_node_ref split, int index,
						double *share);
/* The split that it is in, or none. A preselected space and its cell are in a split of their own.
 */
struct shale_node_ref shale_node_ref_find_parent(const struct shale_model *model,
						 struct shale_node_ref part);
shale_id shale_node_ref_find_subspace(const struct shale_model *model, struct shale_node_ref part);
/* The box of its cell, or that of the window. */
struct shale_box shale_node_ref_box(const struct shale_model *model, struct shale_node_ref part);
/* The cell or its preselected space where the next window goes. */
struct shale_node_ref shale_subspace_find_chosen(const struct shale_model *model,
						 shale_id subspace);

/* The commands below take the id of a part or of a node. */

/* Adds an empty cell beside a cell of the subspace. Beside 0 is where the next window would go. */
shale_id shale_subspace_insert_empty_cell(struct shale_model *model, shale_id subspace,
					  shale_id beside, bool waits);
/* The next window goes there. */
bool shale_node_choose(struct shale_model *model, shale_id id);
/* Splits a cell into equal ones. The new ones wait for windows, on that side of the old one. In a
 * split of that direction they are more children of it. */
bool shale_node_split_even(struct shale_model *model, shale_id id, enum shale_direction side,
			   int count);
bool shale_node_set_waiting(struct shale_model *model, shale_id id, bool waits);
/* Keeps space on that side of the cell for the next window or cell that goes beside it. */
bool shale_node_preselect(struct shale_model *model, shale_id id, enum shale_direction side,
			  double ratio);
bool shale_node_cancel_preselect(struct shale_model *model, shale_id id);
/* The contents of two cells change places: two windows, or a window and nothing. A window takes a
 * preselected space, and in the one of its own cell that ends. The id of a tab is that tab alone.
 */
bool shale_node_swap(struct shale_model *model, shale_id first, shale_id second);

/* The node before the edge that borders the cell on that side: the edge is the right or lower side
 * of that node. 0 = there is none, as in monocle. `split`: only an edge between two children of it,
 * 0 = the nearest edge. In columns the last column has one too. Boxes of a function have no split.
 */
shale_id shale_node_find_edge(const struct shale_model *model, shale_id cell,
			      enum shale_direction side, shale_id split);
/* Moves the right side of the node, or the lower one (top_bottom), right or down when delta is
 * positive. Only the node and the next one change their size, down to the minimum. Of columns only
 * the one before the edge does. For boxes of a function the shares of all windows at the edge
 * change, and the function decides where it goes. */
bool shale_node_move_edge(struct shale_model *model, shale_id id, bool top_bottom, int delta);
/* Where that side is. */
int shale_node_edge(const struct shale_model *model, shale_id id, bool top_bottom);
/* The share of that node in its split. The others keep their proportion. A cell and its preselected
 * space share the cell. */
bool shale_node_set_ratio(struct shale_model *model, shale_id id, double ratio);
/* Scroll: the width of the column that a part is in, as a share of the subspace. Canvas: that of
 * the window. 0: there is none. */
double shale_node_column_width(const struct shale_model *model, shale_id id);
bool shale_node_set_column_width(struct shale_model *model, shale_id id, double width);
/* All of a layout that can be larger than its subspace, as it lies now, and the part of the
 * subspace that shows whole windows. False: the layout is not one of them. */
bool shale_subspace_find_pan(const struct shale_model *model, shale_id id, struct shale_box *all,
			     struct shale_box *view);
/* The same in the layout, for one monitor: with one row over several of them, its columns there. */
bool shale_subspace_find_part(const struct shale_model *model, shale_id id, shale_id monitor,
			      struct shale_box *all, struct shale_box *view);
/* Both have their windows in one row or on one canvas, or are the same one. */
bool shale_subspace_shares_row(const struct shale_model *model, shale_id a, shale_id b);
/* The next one of its row, from left to right. After 0 comes the first one. */
shale_id shale_subspace_next_beside(const struct shale_model *model, shale_id id, shale_id after);
/* The one of its row that is on the monitor, else itself. */
shale_id shale_subspace_find_beside(const struct shale_model *model, shale_id id, shale_id monitor);
/* Where the left side of the column of a window, or on a canvas its own, would be if all went so
 * far to the right, and on which monitor. */
int shale_span_find_place(const struct shale_model *model, shale_id window, int by,
			  shale_id *monitor);
/* Canvas. How far the view can go: a part of the plane with windows stays in view. */
void shale_subspace_limit_view(const struct shale_model *model, shale_id id, int *right, int *down);
/* Canvas. Moves the view over the plane, by pixels, as far as there are windows. When the window
 * with the focus is then out of view, the one nearest to the middle gets it. Without one in view
 * none has it. */
bool shale_subspace_move_view(struct shale_model *model, shale_id id, int right, int down);
/* Canvas. Moves one side of a window, outward when delta is positive. The windows in the way go on
 * as far as they must. */
bool shale_window_move_side(struct shale_model *model, shale_id id, enum shale_direction side,
			    int delta);
/* How near an edge is that a window goes to, in pixels. */
#define SHALE_SNAP_DISTANCE 8

/* Canvas. A tiled window goes to the free place that is nearest to the box, at a side of another
 * window. With free_placement it is any place, and near an edge it goes there. */
bool shale_window_drop(struct shale_model *model, shale_id id, shale_id subspace,
		       struct shale_box box);
/* Where that is. False: it cannot go there. */
bool shale_window_find_drop(const struct shale_model *model, shale_id id, shale_id subspace,
			    struct shale_box box, struct shale_box *drop);
/* Canvas. A tiled window moves by pixels, or gets this box on the monitor of its subspace. When
 * another one is there it goes to the nearest free place, and can pass that one. */
enum shale_put { SHALE_PUT_STAYS, SHALE_PUT_TOO_FAR, SHALE_PUT_MOVED };
enum shale_put shale_window_shift(struct shale_model *model, shale_id id, int right, int down);
enum shale_put shale_window_place(struct shale_model *model, shale_id id, struct shale_box box);
/* The node of that column. */
shale_id shale_node_column(const struct shale_model *model, shale_id id);

/* A split and all splits below it: the one of the id, or the one that a window or a cell is in. */
bool shale_node_flip(struct shale_model *model, shale_id id, enum shale_axis axis);
bool shale_node_equalize(struct shale_model *model, shale_id id);
bool shale_node_balance(struct shale_model *model, shale_id id);

#endif
