// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_CORE_INTERNAL_H
#define SHALE_CORE_INTERNAL_H

#include <string.h>

#include "model.h"

/* Reads the model, writes the arrangement and changes nothing else. The arrangement starts zeroed
 * and can be used again. */
void shale_arrangement_resolve(const struct shale_model *model, struct shale_arrangement *result);
void shale_arrangement_finish(struct shale_arrangement *arrangement);
/* shale_model_update without a memory of where the rows are then: for what the user did not do,
 * such as an unplug. */
void shale_model_resolve(struct shale_model *model);

/* A zeroed row with a new id, or NULL when the table is full. Rows can move. */
void *shale_table_add(struct shale_table *table);
void shale_table_remove(struct shale_table *table, shale_id id);
bool shale_table_has_room(const struct shale_table *table, uint32_t rows);

/* False when the text is empty or too long; then nothing is copied. */
bool shale_text_copy(char *target, size_t size, const char *text);

/* Makes the subspaces that the config lines give for the monitors so far, and drops the others. */
void shale_workspace_lines_apply(struct shale_model *model);

/* The monitor with the focus. While all are away, the last one that had it. */
shale_id shale_monitor_find_newest(const struct shale_model *model);

/* After shale_model_store_focus. `in_place`: the view does not follow it. */
void shale_window_take_focus(struct shale_model *model, struct shale_window *window, bool in_place,
			     bool covered);

/* It leaves its cell. */
void shale_window_enter_subspace(struct shale_model *model, struct shale_window *window,
				 shale_id subspace);
/* The user chose a newer tile, so the maximized ones that wait for it do not come back. A hidden
 * one does. */
void shale_window_end_maximized(struct shale_model *model, shale_id subspace);

/* The window, or the parent of a parent of it. */
bool shale_window_is_in_family(const struct shale_model *model, const struct shale_window *window,
			       shale_id ancestor);

/* It is seen on each workspace of its monitor. */
static inline bool shale_window_follows(const struct shale_window *window) {
	return window->sticky && window->state == SHALE_WINDOW_FLOATING && window->fullscreen == 0;
}

/* It is sticky, and seen on another workspace than its own. */
bool shale_window_is_guest(const struct shale_window *window,
			   const struct shale_arrangement *arrangement);

/* A line names the monitor, or gives it a subspace with "each". */
bool shale_monitor_is_listed(const struct shale_model *model, shale_id id);

/* The workspace becomes the newest one on each monitor that has a subspace of it. */
void shale_workspace_touch(struct shale_model *model, shale_id workspace);

/* The user is on this visible subspace now, for shale_subspace_find_last. */
void shale_subspace_touch(struct shale_model *model, shale_id id);

/* The monitor showed the workspace at that time, or later. */
void shale_shown_workspace_touch(struct shale_model *model, shale_id monitor, shale_id workspace,
				 uint64_t shown);

bool shale_box_overlaps(struct shale_box a, struct shale_box b);
/* Not larger than the area, and inside it. */
struct shale_box shale_box_pull_in(struct shale_box box, struct shale_box area);
/* The box that a smallest size in its tree is a share of. */
struct shale_box shale_subspace_measure(const struct shale_subspace_place *place);
int shale_subspace_min_size(const struct shale_subspace *subspace, struct shale_box area,
			    bool top_bottom);

static inline bool shale_direction_is_top_bottom(enum shale_direction direction) {
	return direction == SHALE_NORTH || direction == SHALE_SOUTH;
}

/* North and west come first in a split. */
static inline bool shale_direction_is_first(enum shale_direction direction) {
	return direction == SHALE_NORTH || direction == SHALE_WEST;
}

static inline int shale_box_extent(struct shale_box box, bool top_bottom) {
	return top_bottom ? box.height : box.width;
}

/* The body adds and removes no node. */
/* NOLINTBEGIN(bugprone-macro-parentheses): a name that it declares cannot have parentheses. */
#define shale_for_each_child(child, model, split)                                                  \
	for (struct shale_node *child = shale_node_find(model, (split)->first); (child) != NULL;   \
	     (child) = shale_node_find(model, (child)->next))
/* NOLINTEND(bugprone-macro-parentheses) */

/* The first child of the split, or the last one for the way back. */
struct shale_node *shale_node_end(const struct shale_model *model, const struct shale_node *split,
				  bool forward);
/* The child of the same split after the node, or before it. */
struct shale_node *shale_node_neighbor(const struct shale_model *model,
				       const struct shale_node *node, bool forward);
/* The next one of them that has space. */
struct shale_node *shale_node_shown_neighbor(const struct shale_model *model,
					     const struct shale_node *node, bool forward);
/* The node, or the first one above it, that shares its split with one that has space. NULL: it has
 * all the space of the subspace. */
const struct shale_node *shale_node_sharing(const struct shale_model *model,
					    const struct shale_node *node);
bool shale_node_has_room(const struct shale_model *model, shale_id subspace, shale_id cell,
			 bool top_bottom);

static inline bool shale_node_is_empty(const struct shale_node *node) {
	return node->window == 0 && node->first == 0;
}

/* Each part has a pixel for each of its cells, also when there is no room for the minimum. */
static inline int shale_least_size(int minimum, int cells) {
	return minimum > cells ? minimum : cells;
}

/* It has space in the tree, also while it is fullscreen. */
static inline bool shale_window_has_space(const struct shale_window *window) {
	return window->state == SHALE_WINDOW_TILED || window->state == SHALE_WINDOW_PSEUDO_TILED;
}

/* It is in its cell, so commands on tiles apply to it. */
static inline bool shale_window_is_tiled(const struct shale_window *window) {
	return shale_window_has_space(window) && window->fullscreen == 0;
}

/* It shows in its cell, or it has none. The other tabs of the cell are not visible. */
static inline bool shale_window_is_front(const struct shale_model *model,
					 const struct shale_window *window) {
	const struct shale_node *cell = shale_node_find(model, window->node);
	return cell == NULL || cell->window == window->id;
}

/* Tabs. Each cell shows the newest one of its windows, and on a canvas all have its spot. */
void shale_tabs_pick(struct shale_model *model);
/* Another window has space in the same cell. */
bool shale_window_shares_cell(const struct shale_model *model, const struct shale_window *window);
/* The one that shows in the cell. While that one is fullscreen it is the newest one of the others,
 * and NULL when all are. */
const struct shale_window *shale_node_find_tile(const struct shale_model *model,
						const struct shale_node *cell);
/* False: it is the only window of its cell, and stays in it. */
bool shale_tabs_leave(struct shale_model *model, struct shale_window *window);
/* The window has no cell. As in shale_window_move_to_tabs. */
void shale_tabs_join(struct shale_model *model, struct shale_window *window,
		     const struct shale_window *target, int place);
/* In a subspace without tabs all but the front one get a cell of their own. Each function that can
 * bring a whole cell to another subspace ends with it. Not an update: it adds cells, which can move
 * the table under a caller that holds one. */
void shale_tabs_end(struct shale_model *model);

/* Tree. The windows of a subspace that have no cell are not in it. */
/* A window that opens takes a waiting cell, and false means that no cell has room for two. */
bool shale_node_insert(struct shale_model *model, struct shale_window *window, bool opens);
bool shale_node_insert_beside(struct shale_model *model, struct shale_window *window,
			      shale_id target, enum shale_direction side);
/* The cell is open and has room for a new cell beside it. */
bool shale_node_takes_neighbor(const struct shale_model *model,
			       const struct shale_subspace *subspace, shale_id cell);
bool shale_node_insert_next_to(struct shale_model *model, struct shale_window *window,
			       shale_id cell);
/* It can be split and swapped: it is empty, or a window in it is tiled. */
bool shale_node_is_open_cell(const struct shale_model *model, const struct shale_node *node);
struct shale_subspace *shale_node_find_subspace(const struct shale_model *model, shale_id id);
/* The first empty cell in or below this node that waits for a window, or 0. */
shale_id shale_node_find_waiting(const struct shale_model *model, shale_id id);
/* The whole tree of a subspace goes beside the tree of another one. False: the table is full. */
bool shale_node_merge(struct shale_model *model, struct shale_subspace *from,
		      struct shale_subspace *to);
/* The cell of a part: the one with the window, or that keeps the space. A node is its own. 0 = the
 * id finds nothing. */
shale_id shale_node_ref_node(const struct shale_model *model, shale_id id);
/* Its cell goes, unless other windows are in it. */
void shale_node_unlink(struct shale_model *model, struct shale_window *window);
/* The window has no cell, and this one is empty. */
void shale_node_fill(struct shale_model *model, struct shale_window *window, shale_id cell);
/* The next or previous cell with a tiled window. Node 0 gives the first or the last one. */
shale_id shale_node_next_cell(const struct shale_model *model, shale_id root, shale_id id,
			      bool forward);

/* Moves all, with the box in it, as little as brings the box in view. When it rests, a part
 * of the box is enough. The box begins at the corner of all. */
void shale_pan_follow(struct shale_box *all, struct shale_box box, struct shale_box view,
		      bool rests);

static inline bool shale_pan_rests(const struct shale_subspace *subspace,
				   const struct shale_window *newest) {
	return newest != NULL &&
	       (subspace->layout == SHALE_LAYOUT_CANVAS ? subspace->plane.rests
							: subspace->pan.rests) == newest->id;
}

/* In the layout that it has now. NULL: the view does not rest. */
static inline void shale_pan_set_rest(struct shale_subspace *subspace,
				      const struct shale_window *window) {
	const shale_id id = window != NULL ? window->id : 0;
	if (subspace->layout == SHALE_LAYOUT_CANVAS) {
		subspace->plane.rests = id;
	} else if (subspace->layout == SHALE_LAYOUT_COLUMNS) {
		subspace->pan.rests = id;
	}
}

/* The share is still right for a view of another size, where rounded edges can move all by a pixel.
 * So it has the same place again when the monitor comes back. */
bool shale_pan_is_rounded(double share, double now, int size, int exact_size);

/* The part of the subspace that shows whole windows. */
struct shale_box shale_subspace_view(const struct shale_subspace *subspace, struct shale_box area);

/* A monitor that shows a layout: where whole windows are in view, and how far along that begins. */
struct shale_span_part {
	shale_id monitor;
	struct shale_box view;
	int from;
};

/* The subspaces that share one layout, in the order of their monitors, and its parts from left to
 * right. While no monitor shows it, the parts are as if all of its monitors did. */
struct shale_span {
	shale_id *members;
	struct shale_span_part *parts;
	int member_count, part_count;
	int width;     /* of the parts together */
	int unit;      /* that of the narrowest monitor, also of one that does not show it */
	int y, height; /* what is free on all of them */
	bool visible, one_away;
};

/* Where a subspace belongs: the first monitor of its list that shale has seen, else the one where
 * it is. NULL: there is none. */
const struct shale_monitor *shale_span_home(const struct shale_model *model,
					    const struct shale_arrangement *result,
					    const struct shale_subspace *subspace);
/* Fills in the lead of each subspace. It needs their monitors. */
void shale_spans_find(const struct shale_model *model, struct shale_arrangement *result);
struct shale_span shale_span_find(const struct shale_model *model,
				  const struct shale_arrangement *result, shale_id lead);
void shale_span_finish(struct shale_span *span);
/* Nothing is between them: the same layout, which spans, and monitors beside each other. */
bool shale_span_fits(const struct shale_model *model, const struct shale_arrangement *result,
		     const struct shale_subspace *a, const struct shale_subspace *b);
/* NULL: the monitor does not show it. */
const struct shale_span_part *shale_span_find_part(const struct shale_span *span, shale_id monitor);
/* The part with most of it, or the nearest one. */
const struct shale_span_part *shale_span_part_at(const struct shale_span *span, int along,
						 int width);
/* Others share its layout. */
bool shale_subspace_is_joined(const struct shale_model *model,
			      const struct shale_arrangement *result, shale_id id);
/* The one of them that is at home on the monitor. Else it is the subspace itself. */
shale_id shale_span_member_on(const struct shale_model *model,
			      const struct shale_arrangement *result, shale_id id,
			      shale_id monitor);
/* NULL: it does not rest. */
void shale_span_set_rest(struct shale_model *model, shale_id subspace,
			 const struct shale_window *window);
/* The window becomes the newest one and is in view already: what rests goes on resting. */
void shale_span_pass_rest(struct shale_model *model, const struct shale_window *window);
/* On a canvas the user put it there: it is in the tree of the monitor that shows it. */
void shale_window_follow_monitor(struct shale_model *model, struct shale_window *window);
/* A tile that enters goes beside the last used one that the monitor of the subspace shows, which
 * can be in the tree of another one. */
shale_id shale_span_find_entry(struct shale_model *model, shale_id subspace,
			       const struct shale_window *window);

/* Scroll. The top split whose children are the columns. */
bool shale_node_is_row(const struct shale_node *node);
/* The column that the node is in, or is. The row gives itself. */
struct shale_node *shale_node_find_column(const struct shale_model *model, shale_id id);
/* Gives the columns and the row their boxes. The cells are counted before. */
void shale_columns_place(const struct shale_model *model, const struct shale_span *span,
			 struct shale_arrangement *result);
/* The column after this one or before it that has space, also in the tree of the next monitor. */
struct shale_node *shale_columns_neighbor(const struct shale_model *model,
					  const struct shale_node *column, bool forward);
/* Of those that show the row of the window, the one at the end of that side. */
shale_id shale_columns_last_monitor(const struct shale_model *model,
				    const struct shale_window *window,
				    enum shale_direction direction);
/* The window whose column is in view: the newest focused one. A fullscreen one counts, so that it
 * comes back to the same place. */
const struct shale_window *shale_columns_newest(const struct shale_model *model,
						const struct shale_subspace *subspace);
/* The same for all subspaces of a row. */
const struct shale_window *shale_span_newest(const struct shale_model *model,
					     const struct shale_arrangement *result, shale_id lead);
void shale_columns_store(struct shale_model *model);
/* The cell goes: another one keeps the place of the row. */
void shale_columns_leave_cell(struct shale_model *model, struct shale_subspace *subspace,
			      shale_id cell);
/* The cell beside which a window goes that moves to that side: in its own column when others are
 * there, else in the next one. 0: it is alone at the end. */
shale_id shale_columns_find_side(const struct shale_model *model, shale_id cell, bool forward);
/* A tile that was fullscreen on `monitor` is below another fullscreen window now. The row or the
 * plane goes so far that it is whole on `monitor`, and stays where it is when it ends before that.
 */
void shale_span_uncover(struct shale_model *model, const struct shale_window *window,
			shale_id monitor);
/* Moves the right side of a column. */
bool shale_columns_move_edge(struct shale_model *model, struct shale_node *column, int delta);

/* Canvas, canvas_join.c. Subspaces that go over several monitors together get one plane, and those
 * that do not any more have one each. False: no window and no view moved. */
bool shale_canvas_join(struct shale_model *model);
/* Only the first half: none parts. False: there were none to join. */
bool shale_canvas_unite(struct shale_model *model);
/* What it needs of canvas.c. A window has its spot also while it is hidden or fullscreen. One that
 * floats left it free, and of the tabs of a cell only the front one counts. */
bool shale_window_has_spot(const struct shale_model *model, const struct shale_window *window);
/* The first free spot from there on in one direction. */
struct shale_spot shale_canvas_find_free(const struct shale_model *model, shale_id subspace,
					 shale_id except, struct shale_spot spot,
					 enum shale_direction direction);
/* The subspace that stands for all that share its layout. */
shale_id shale_subspace_find_lead(const struct shale_model *model, shale_id subspace);
/* The least share of the view that a window has, as wide or as high. */
#define SHALE_CANVAS_LEAST_SIZE 0.05

/* Canvas. Each window of a canvas that has no spot yet gets one. False: none did. */
bool shale_canvas_settle(struct shale_model *model);
/* By so many pixels, on each monitor that shows it. */
void shale_canvas_move_plane(struct shale_model *model, shale_id id, int right, int down);
/* Before the layout changes to canvas: the first time each window gets a spot where it is now. */
void shale_canvas_enter(struct shale_model *model, struct shale_subspace *subspace);
/* Where the plane is, so that the newest window is in view. */
void shale_canvas_place(const struct shale_model *model, const struct shale_span *span,
			struct shale_arrangement *result);
/* Where a window with that spot is now. */
struct shale_box shale_canvas_box(const struct shale_model *model, shale_id subspace,
				  struct shale_spot spot);
void shale_canvas_store(struct shale_model *model);
/* The spots of both are on one plane, also while they have another layout. */
bool shale_subspace_shares_plane(const struct shale_model *model, shale_id a, shale_id b);
/* And both are canvases now. Also when an unplug took them apart: they can be one again. */
bool shale_canvas_is_shared(const struct shale_model *model, shale_id a, shale_id b);
/* The box around all its windows, and the view. */
bool shale_canvas_find_extent(const struct shale_model *model,
			      const struct shale_subspace *subspace, struct shale_box *all,
			      struct shale_box *view);
bool shale_canvas_find_part(const struct shale_model *model, const struct shale_subspace *subspace,
			    shale_id monitor, struct shale_box *all, struct shale_box *view);
/* The last used one that has a spot, other than this one. Of several monitors only what that one
 * shows counts. */
const struct shale_window *shale_canvas_newest_on(const struct shale_model *model,
						  const struct shale_window *except,
						  shale_id monitor);
/* For a new window: a free side of the other one, first in view on the monitor and then on another
 * one. NULL: the corner of the view. `stays`: not on another one. */
struct shale_spot shale_canvas_find_spot(const struct shale_model *model,
					 const struct shale_window *window,
					 const struct shale_window *beside, shale_id monitor,
					 bool stays);
/* The first free one from that side of the other window on. */
struct shale_spot shale_canvas_find_spot_at(const struct shale_model *model,
					    const struct shale_window *window,
					    const struct shale_window *other,
					    enum shale_direction side);
bool shale_canvas_is_at(struct shale_spot a, struct shale_spot b);
/* It comes back to its spot, unless another one is there now. */
void shale_canvas_free_spot(struct shale_model *model, struct shale_window *window);
/* Its left side stays. */
bool shale_canvas_set_width(struct shale_model *model, struct shale_window *window, double width);
bool shale_canvas_move_toward(struct shale_model *model, struct shale_window *window,
			      enum shale_direction direction);

/* Function. The tree gave the windows their boxes before, and these take their place. False: they
 * stay, as there is no answer, or a box is below the minimum. */
bool shale_custom_layout_place(const struct shale_model *model,
			       const struct shale_subspace *subspace,
			       struct shale_arrangement *result);
/* Whether a window can open beside a cell: the function makes room for it, or each one would be too
 * small, or this is for the tree to say. */
enum shale_room { SHALE_ROOM_YES, SHALE_ROOM_NO, SHALE_ROOM_AS_TREE };
enum shale_room shale_custom_layout_find_room(const struct shale_model *model,
					      const struct shale_subspace *subspace,
					      shale_id window, shale_id beside);
/* As shale_node_find_edge and shale_node_move_edge. */
shale_id shale_custom_layout_find_edge(const struct shale_model *model, shale_id cell,
				       enum shale_direction side);
bool shale_custom_layout_move_edge(struct shale_model *model, struct shale_subspace *subspace,
				   shale_id cell, bool top_bottom, int delta);

#endif
