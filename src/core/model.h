// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_CORE_MODEL_H
#define SHALE_CORE_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The window model: which screens, workspaces, sections and windows exist (stored), and where each
 * one is now (calculated, in shale_model.now). Every command below updates `now` before it returns.
 * A command returns false, or id 0, when it changed nothing. */

/* The low 16 bits are the row, the high 16 bits count the reuses of that row. 0 is no object. An id
 * of a removed object finds nothing. */
typedef uint32_t shale_id;

enum {
	SHALE_ROWS_MAX = 65536,	   /* per table */
	SHALE_NAME_SIZE = 64,	   /* 63 bytes and the end */
	SHALE_IDENTITY_SIZE = 256, /* 255 bytes and the end */
	SHALE_PREFERENCES_MAX = 4, /* screens that one section names */
};

/* Clockwise, so that a rotation is an addition. */
enum shale_direction { SHALE_NORTH, SHALE_EAST, SHALE_SOUTH, SHALE_WEST };

enum shale_axis { SHALE_HORIZONTAL, SHALE_VERTICAL };

/* Tiled: fills its cell. Pseudo-tiled: keeps its own size in the middle of its cell. Floating: has
 * a box, and can keep a cell as its place in the tree. Scratch: in no section, and visible above
 * all other windows exactly while it has the focus. */
enum shale_window_mode {
	SHALE_WINDOW_TILED,
	SHALE_WINDOW_PSEUDO_TILED,
	SHALE_WINDOW_FLOATING,
	SHALE_WINDOW_SCRATCH,
};

/* Tree: each tiled window has its cell. Monocle: the newest focused one fills the section, and the
 * others are not visible. */
enum shale_section_layout { SHALE_LAYOUT_TREE, SHALE_LAYOUT_MONOCLE };

struct shale_box {
	int x, y, width, height;
};

struct shale_table {
	void *rows; /* each row starts with its id; 0 = free */
	uint16_t *generations;
	uint32_t count, capacity;
	uint32_t first_free; /* no row before this one is free */
	size_t row_size;
};

struct shale_screen {
	shale_id id;
	bool connected;
	bool external;
	bool by_port; /* another display has the same identity, so the port tells them apart */
	char identity[SHALE_IDENTITY_SIZE];
	char port[SHALE_NAME_SIZE];
	char name[SHALE_NAME_SIZE]; /* what sections prefer, such as "primary"; can be empty */
	struct shale_box box;	    /* all of it, for fullscreen windows */
	struct shale_box area;	    /* what panels leave free */
	uint64_t focused;	    /* model clock */
};

/* A screen showed a workspace. The newest one that has a section there is shown. */
struct shale_view {
	shale_id id, screen, workspace;
	uint64_t shown; /* model clock */
};

struct shale_workspace {
	shale_id id;
	char name[SHALE_NAME_SIZE];
};

struct shale_section {
	shale_id id, workspace;
	shale_id root;	      /* node */
	shale_id own_screen;  /* from an "each" line: this screen comes before the preferences */
	shale_id last_screen; /* where the user opened it: for "any", or on an unlisted screen */
	uint32_t order;	      /* as in the config */
	bool dropped;	      /* the config does not have it any more */
	enum shale_section_layout layout;
	int preference_count;
	char key[SHALE_NAME_SIZE];
	char preferences[SHALE_PREFERENCES_MAX][SHALE_NAME_SIZE]; /* screen names, best first */
};

struct shale_window {
	shale_id id;
	shale_id section; /* 0 = scratch */
	shale_id node; /* its cell. A window that floats keeps the cell as its place in the tree */
	enum shale_window_mode mode;
	shale_id parent;     /* the window that it is a dialog of */
	bool hidden;	     /* not visible until the user focuses it. It keeps its cell */
	bool sticky;	     /* floating: visible on every workspace of its screen */
	uint64_t fullscreen; /* model clock; 0 = no. It returns to the mode, the cell and the box */
	struct shale_box box; /* floating, relative to the screen; width 0 = default */
	int box_screen_width, box_screen_height; /* the screen size it was set on */
	uint64_t focused;			 /* model clock */
};

/* A split with two children, a cell with one window, or an empty cell. */
struct shale_node {
	shale_id id, parent, child[2], window;
	double ratio; /* share of the first child */
	bool stacked; /* the first child is above the second, not left of it */
	bool waits; /* empty cell: the next window that opens takes it. Otherwise it stays empty */
	bool preselected;
	enum shale_direction preselect_direction;
	double preselect_ratio; /* share of the first one of the cell and the space */
};

struct shale_screen_place {
	shale_id workspace;
	shale_id cover; /* the fullscreen window in front. Its dialogs are above it */
};

struct shale_section_place {
	shale_id screen; /* 0 = parked */
	int preference;	 /* 0 = its best choice; higher is further down its list */
	bool visible;
	bool takes_space; /* false: other sections share the screen, and this one has no tile */
	shale_id monocle; /* the window that monocle shows */
	struct shale_box area;
};

struct shale_window_place {
	shale_id screen;
	bool visible;
	bool covered; /* visible, but below a fullscreen window */
	struct shale_box box;
};

struct shale_node_place {
	struct shale_box box;
	struct shale_box preselection;
	int cells; /* cells with space in or below this node: tiled windows and empty cells */
};

/* Where everything is. The arrays are indexed with shale_id_row(). Gaps and borders are not in the
 * boxes. A parked section has the boxes of an imaginary screen. */
struct shale_arrangement {
	struct shale_screen_place *screens;
	struct shale_section_place *sections;
	struct shale_window_place *windows;
	struct shale_node_place *nodes;
	uint32_t screen_count, section_count, window_count, node_count;
	shale_id focus, focus_screen;
	shale_id focus_section; /* where a new window opens */
};

struct shale_layout_settings {
	int min_width, min_height;
	double min_ratio; /* of the section; the larger minimum counts */
	double split_ratio;
	double floating_width, floating_height; /* default box, as a share of the screen */
	double scratch_width, scratch_height;
};

/* One line of the config: a section for a workspace. The preferences are screen names, best first,
 * and "any" is any screen. With "any" first, the section opens on the focused screen when it is
 * first used, and stays there. A screen that no line lists is blank until the user opens a
 * workspace there. When only such screens are connected, all lines act as if they end with "any".
 */
struct shale_section_rule {
	const char *key; /* finds the section again on a reload */
	const char *workspace;
	const char *preferences[SHALE_PREFERENCES_MAX]; /* up to the first NULL */
	bool each_external; /* one for each external screen that no line names, on that screen */
};

struct shale_model {
	struct shale_table screens, views, workspaces, sections, windows, nodes;
	struct shale_rule *rules; /* the config lines */
	uint32_t rule_count;
	struct shale_layout_settings layout; /* call shale_model_update after a change */
	uint64_t clock;
	shale_id primary;   /* screen: the first choice for "any", and for the focus at the start */
	shale_id focus;	    /* 0 = the newest focused screen decides */
	bool focus_covered; /* the user focused it below a fullscreen window */
	struct shale_arrangement now;
};

/* What an output reports. */
struct shale_display {
	const char *identity, *port;
	struct shale_box box;
	struct shale_box area; /* inside the box: the part that panels leave free */
	bool external;	       /* not the panel of a laptop */
};

/* A window that opens. With all fields 0 it is a tiled one in the focused section. */
struct shale_opening {
	shale_id section; /* 0 = the one of a visible parent, else the focused one */
	shale_id parent;
	enum shale_window_mode mode;
	bool hidden;
	bool leaves_focus; /* the window with the focus keeps it */
};

static inline uint32_t shale_id_row(shale_id id) { return id & 0xffff; }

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

static inline struct shale_screen *shale_screen_find(const struct shale_model *model, shale_id id) {
	return shale_table_find(&model->screens, id);
}

static inline struct shale_workspace *shale_workspace_find(const struct shale_model *model,
							   shale_id id) {
	return shale_table_find(&model->workspaces, id);
}

static inline struct shale_section *shale_section_find(const struct shale_model *model,
						       shale_id id) {
	return shale_table_find(&model->sections, id);
}

static inline struct shale_window *shale_window_find(const struct shale_model *model, shale_id id) {
	return shale_table_find(&model->windows, id);
}

static inline struct shale_node *shale_node_find(const struct shale_model *model, shale_id id) {
	return shale_table_find(&model->nodes, id);
}

static inline bool shale_section_is_any(const struct shale_section *section) {
	return section->own_screen == 0 && strcmp(section->preferences[0], "any") == 0;
}

/* Nobody used it so far, so it is on no screen. */
static inline bool shale_section_is_unopened(const struct shale_section *section) {
	return section->last_screen == 0 && shale_section_is_any(section);
}

void shale_model_init(struct shale_model *model);
void shale_model_finish(struct shale_model *model);
void shale_model_update(struct shale_model *model);

/* Reads the model, writes the arrangement and changes nothing else. The arrangement starts zeroed
 * and can be used again. */
void shale_arrangement_resolve(const struct shale_model *model, struct shale_arrangement *result);
void shale_arrangement_finish(struct shale_arrangement *arrangement);

/* A display that was here before gets its old screen back, on any port. */
shale_id shale_screen_connect(struct shale_model *model, struct shale_display display);
bool shale_screen_disconnect(struct shale_model *model, shale_id id);
bool shale_screen_set_name(struct shale_model *model, shale_id id, const char *name);
bool shale_screen_set_area(struct shale_model *model, shale_id id, struct shale_box area);
bool shale_screen_focus(struct shale_model *model, shale_id id);
/* The connected screen that had the focus before the focused one, or 0. */
shale_id shale_screen_find_last(const struct shale_model *model);
/* It is kept while the screen is away. 0 = none. */
bool shale_screen_set_primary(struct shale_model *model, shale_id id);
shale_id shale_screen_find_toward(const struct shale_model *model, shale_id from,
				  enum shale_direction direction);

/* The first config, or a reload. A section keeps its windows as long as its key is there. The
 * windows of a dropped one move to the first section of its workspace, or of the workspace before
 * it. False: a line is wrong, and nothing changed. */
bool shale_model_configure(struct shale_model *model, const struct shale_section_rule *rules,
			   uint32_t count);

/* Shows it where it is. When the focused screen is one that no line lists, a hidden workspace opens
 * there and stays. */
bool shale_workspace_show(struct shale_model *model, shale_id id);
/* The focused screen shows a hidden workspace when it is blank and no line lists it. */
void shale_workspace_fill_blank(struct shale_model *model);

/* An unopened section opens on the focused screen. Each command that uses a section calls this. */
void shale_section_open(struct shale_model *model, shale_id id);
/* The section of a workspace that is on the screen, else one that is on another screen, else a
 * parked one. Workspace 0 means all of them. */
shale_id shale_section_find_for(const struct shale_model *model,
				const struct shale_arrangement *arrangement, shale_id workspace,
				shale_id screen);
/* The user is on this visible section now, for shale_section_find_last. */
void shale_section_touch(struct shale_model *model, shale_id id);
/* The section that had the focus before `focused`, or 0. Those of one workspace count as one, and a
 * parked one does not count. */
shale_id shale_section_find_last(const struct shale_model *model, shale_id focused);
bool shale_section_swap(struct shale_model *model, shale_id first, shale_id second);
bool shale_section_set_layout(struct shale_model *model, shale_id id,
			      enum shale_section_layout layout);
bool shale_section_rotate_windows(struct shale_model *model, shale_id id, bool forward);

/* The window takes the focus in the focused section, except below a fullscreen window that is not
 * its parent, or as a scratch window. A tiled one floats when no cell has room for two. On a screen
 * that shows no workspace, a hidden one opens for it. */
shale_id shale_window_open(struct shale_model *model, struct shale_opening opening);
/* The parent of a dialog gets the focus back. */
bool shale_window_close(struct shale_model *model, shale_id id);
/* This also shows a hidden window, a hidden workspace or a scratch window. */
bool shale_window_focus(struct shale_model *model, shale_id id);
/* 0 = none. False: the parent is a dialog of the window. */
bool shale_window_set_parent(struct shale_model *model, shale_id id, shale_id parent);
bool shale_window_set_hidden(struct shale_model *model, shale_id id, bool hidden);
bool shale_window_hide_scratch(struct shale_model *model, shale_id id);
bool shale_window_focus_toward(struct shale_model *model, enum shale_direction direction,
			       bool cross_screens);
bool shale_window_focus_next(struct shale_model *model, bool forward);
/* Ends fullscreen. A scratch window goes to the focused section and takes the focus. */
bool shale_window_set_mode(struct shale_model *model, shale_id id, enum shale_window_mode mode);
bool shale_window_set_fullscreen(struct shale_model *model, shale_id id, bool fullscreen);
/* A tiled window floats from then on. */
bool shale_window_set_sticky(struct shale_model *model, shale_id id, bool sticky);
/* The box of a floating window, in the coordinates of the screens. A pseudo-tiled one takes the
 * size. */
bool shale_window_set_box(struct shale_model *model, shale_id id, struct shale_box box);
/* Gives a floating window this size, in the middle of its parent or else of the screen. */
bool shale_window_center(struct shale_model *model, shale_id id, int width, int height);
bool shale_window_move_to_section(struct shale_model *model, shale_id id, shale_id section);
/* Next to a tiled window, on that side of it. */
bool shale_window_move_beside(struct shale_model *model, shale_id id, shale_id target,
			      enum shale_direction side);
/* Next to a cell: in its preselected space, or on its longer side. */
bool shale_window_move_next_to(struct shale_model *model, shale_id id, shale_id cell);
bool shale_window_move_toward(struct shale_model *model, shale_id id,
			      enum shale_direction direction);
bool shale_window_swap(struct shale_model *model, shale_id first, shale_id second);
/* Moves the split on that side of the window. A positive delta moves it right or down. */
bool shale_window_resize(struct shale_model *model, shale_id id, enum shale_direction side,
			 int delta);

/* Adds an empty cell beside a cell of the section. Beside 0 is where the next window would go. */
shale_id shale_section_insert_empty_cell(struct shale_model *model, shale_id section,
					 shale_id beside, bool waits);
/* Splits a cell into equal ones. The new ones wait for windows, on that side of the old one. */
bool shale_node_split_even(struct shale_model *model, shale_id id, enum shale_direction side,
			   int count);
bool shale_node_set_waiting(struct shale_model *model, shale_id id, bool waits);
bool shale_node_remove_empty(struct shale_model *model, shale_id id);
/* Keeps space on that side of the cell for the next window or cell that goes beside it. */
bool shale_node_preselect(struct shale_model *model, shale_id id, enum shale_direction side,
			  double ratio);
bool shale_node_cancel_preselect(struct shale_model *model, shale_id id);
/* The contents of two cells change places: two windows, or a window and nothing. */
bool shale_node_swap(struct shale_model *model, shale_id first, shale_id second);

/* For all splits from this node down. The root of a section changes the whole section. */
bool shale_node_rotate(struct shale_model *model, shale_id id, int degrees);
bool shale_node_flip(struct shale_model *model, shale_id id, enum shale_axis axis);
bool shale_node_equalize(struct shale_model *model, shale_id id);
bool shale_node_balance(struct shale_model *model, shale_id id);

#endif
