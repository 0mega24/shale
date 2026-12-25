// SPDX-License-Identifier: BSD-2-Clause
/* layout(): a Lua function that gives the tiled windows of a subspace their boxes. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "lua_internal.h"

/* One of the last two questions for a subspace, and its answer: the function runs only for a new
 * one. */
struct lua_layout_answer {
	struct wl_list link;
	int module; /* always 0: it goes with the config */
	shale_id subspace;
	const struct lua_pending_layout *layout;
	int width, height, count;
	bool good;
	struct {
		struct shale_tile tile;
		struct shale_box box;
	} rows[];
};
ASSERT_ITEM(struct lua_layout_answer);

static struct lua_pending_layout *find_layout(const struct shale_lua_pending *config,
					      const char *name) {
	struct lua_pending_layout *layout;
	wl_list_for_each(layout, &config->layouts, link) {
		if (strcmp(layout->name, name) == 0) {
			return layout;
		}
	}
	return NULL;
}

/* layout("thirds", function(area, windows) ... return boxes end) */
int shale_lua_call_layout(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	struct lua_pending_layout layout = {0};
	const char *name = shale_lua_check_name(L, "layout");
	int built_in;
	if (ipc_value_of(ipc_layouts, name, &built_in) || strcmp(name, "next") == 0 ||
	    strcmp(name, "prev") == 0) {
		return luaL_error(L, "layout('%s'): shale has this word already", name);
	}
	STAGE_STR(L, layout.name, name, "layout name");
	luaL_checktype(L, 2, LUA_TFUNCTION);
	if (find_layout(pending, name) != NULL) {
		return luaL_error(L, "layout('%s'): there is one with this name already", name);
	}
	lua_pushvalue(L, 2);
	layout.function = luaL_ref(L, LUA_REGISTRYINDEX);
	STAGE(pending, &pending->layouts, layout);
	return 0;
}

bool shale_lua_has_layout(const struct shale_server *server, const char *name) {
	return server->lua_applied != NULL && find_layout(server->lua_applied, name) != NULL;
}

/* The function can stand below the line that names it, so this is for the end of the load. */
void shale_lua_check_layouts(struct shale_lua_pending *pending) {
	struct lua_pending_config *c, *tmp;
	wl_list_for_each_safe(c, tmp, &pending->configs, link) {
		int built_in;
		if (strcmp(c->key, "layout.default") != 0 ||
		    ipc_value_of(ipc_layouts, c->value, &built_in) ||
		    find_layout(pending, c->value) != NULL) {
			continue;
		}
		char err[512];
		snprintf(err, sizeof(err),
			 "%slayout.default: '%s' is not tree, monocle, columns or canvas, and no "
			 "layout() has this name%s",
			 c->where, c->value, ipc_renamed("layout", c->value));
		shale_lua_report_error(pending, err);
		wl_list_remove(&c->link);
		free(c);
	}
}

static void set_number(lua_State *L, const char *key, double value) {
	lua_pushnumber(L, value);
	lua_setfield(L, -2, key);
}

/* A number of the box at the top of the stack. */
static double check_side(lua_State *L, int box, const char *key) {
	lua_getfield(L, -1, key);
	if (lua_type(L, -1) != LUA_TNUMBER) {
		luaL_error(L, "%s of box %d is a %s, not a number", key, box, luaL_typename(L, -1));
	}
	double value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return value;
}

/* The edges round, not the sizes, so windows that touch still do. A sum of shares is a bit less
 * than a half now and then, so a half rounds up with some room. */
static int round_edge(double edge) { return (int)floor(edge + 0.5 + 1e-6); }

static struct shale_box check_box(lua_State *L, int number, const struct lua_layout_answer *area) {
	lua_rawgeti(L, -1, number);
	if (!lua_istable(L, -1)) {
		luaL_error(L, "box %d is a %s, not a table", number, luaL_typename(L, -1));
	}
	double x = check_side(L, number, "x"), y = check_side(L, number, "y");
	double right = x + check_side(L, number, "width");
	double bottom = y + check_side(L, number, "height");
	lua_pop(L, 1);
	/* Also false for a number that is none. */
	if (!(x > -0.5 && y > -0.5 && right >= x && bottom >= y && right < area->width + 0.5 &&
	      bottom < area->height + 0.5)) {
		luaL_error(L, "box %d is not inside the area of %dx%d", number, area->width,
			   area->height);
	}
	struct shale_box box = {.x = round_edge(x), .y = round_edge(y)};
	box.width = round_edge(right) - box.x;
	box.height = round_edge(bottom) - box.y;
	if (box.width < 1 || box.height < 1) {
		luaL_error(L, "box %d is empty", number);
	}
	return box;
}

static bool overlap(struct shale_box a, struct shale_box b) {
	return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
	       b.y < a.y + a.height;
}

static int ask(lua_State *L) {
	struct lua_layout_answer *answer = lua_touserdata(L, 1);
	lua_rawgeti(L, LUA_REGISTRYINDEX, answer->layout->function);
	lua_newtable(L);
	set_number(L, "x", 0);
	set_number(L, "y", 0);
	set_number(L, "width", answer->width);
	set_number(L, "height", answer->height);
	lua_createtable(L, answer->count, 0);
	for (int i = 0; i < answer->count; i++) {
		lua_newtable(L);
		set_number(L, "id", answer->rows[i].tile.window);
		set_number(L, "weight_x", answer->rows[i].tile.shares[0]);
		set_number(L, "weight_y", answer->rows[i].tile.shares[1]);
		lua_rawseti(L, -2, i + 1);
	}
	lua_call(L, 2, 1);
	if (!lua_istable(L, -1)) {
		return luaL_error(L, "it returned a %s, not a list of boxes", luaL_typename(L, -1));
	}
	int count = (int)lua_objlen(L, -1);
	if (count != answer->count) {
		return luaL_error(L, "it returned %d boxes for %d windows", count, answer->count);
	}
	for (int i = 0; i < count; i++) {
		answer->rows[i].box = check_box(L, i + 1, answer);
		for (int j = 0; j < i; j++) {
			if (overlap(answer->rows[i].box, answer->rows[j].box)) {
				return luaL_error(L, "boxes %d and %d overlap", j + 1, i + 1);
			}
		}
	}
	return 0;
}

/* One error per layout and load: a layout that fails does so for each window that opens. */
static void refuse(struct shale_lua_pending *config, lua_State *L,
		   struct lua_pending_layout *layout) {
	const char *error = lua_tostring(L, -1);
	if (!layout->reported) {
		layout->reported = true;
		shale_lua_report_error(
		    config, lua_pushfstring(L, "layout('%s'): %s", layout->name,
					    error != NULL ? error : "unknown Lua error"));
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
}

static bool run(struct shale_lua_pending *config, struct lua_pending_layout *layout,
		struct lua_layout_answer *answer) {
	/* A command of another function can ask, in the middle of that call. */
	lua_State *caller = config->caller, *L = caller != NULL ? caller : config->L;
	bool outer_fatal = config->fatal, loaded = config->loaded;
	struct shale_lua_running outer = shale_lua_push_limit(L, SHALE_LUA_CALL_LIMIT);
	config->fatal = false;
	config->loaded = true; /* the first ones run while the load is applied */
	config->arranges = true;
	int status = lua_cpcall(L, ask, answer);
	config->arranges = false;
	config->loaded = loaded;
	layout->strikes = config->fatal ? layout->strikes + 1 : 0;
	config->fatal = outer_fatal;
	if (caller != NULL) {
		shale_lua_pop_limit(L, &outer);
	} else {
		lua_sethook(L, NULL, 0, 0);
	}
	if (status != LUA_OK) {
		refuse(config, L, layout);
	}
	return status == LUA_OK;
}

static bool is_same(const struct lua_layout_answer *answer, const struct lua_pending_layout *layout,
		    const struct shale_layout_question *question) {
	if (answer->layout != layout || answer->width != question->width ||
	    answer->height != question->height || answer->count != question->count) {
		return false;
	}
	for (int i = 0; i < answer->count; i++) {
		const struct shale_tile *a = &answer->rows[i].tile, *b = &question->tiles[i];
		if (a->window != b->window || a->shares[0] != b->shares[0] ||
		    a->shares[1] != b->shares[1]) {
			return false;
		}
	}
	return true;
}

/* Drops the older one of two others: a window that opens asks for it and without it in turn. */
static struct lua_layout_answer *find_answer(struct shale_lua_pending *config,
					     const struct lua_pending_layout *layout,
					     const struct shale_layout_question *question) {
	struct lua_layout_answer *answer, *tmp;
	int others = 0;
	wl_list_for_each_safe(answer, tmp, &config->answers, link) {
		if (answer->subspace != question->subspace) {
			continue;
		}
		if (is_same(answer, layout, question)) {
			return answer;
		}
		if (++others == 2) {
			wl_list_remove(&answer->link);
			free(answer);
		}
	}
	return NULL;
}

bool shale_lua_arrange(void *data, const struct shale_layout_question *question,
		       struct shale_box *boxes) {
	struct shale_lua_pending *config = data;
	struct lua_pending_layout *layout = find_layout(config, question->custom_layout);
	if (layout == NULL || layout->strikes >= SHALE_LUA_STRIKES) {
		return false;
	}
	struct lua_layout_answer *answer = find_answer(config, layout, question);
	if (answer == NULL) {
		answer = shale_xcalloc(1, sizeof(*answer) +
					      (size_t)question->count * sizeof(answer->rows[0]));
		answer->subspace = question->subspace;
		answer->layout = layout;
		answer->width = question->width;
		answer->height = question->height;
		answer->count = question->count;
		for (int i = 0; i < question->count; i++) {
			answer->rows[i].tile = question->tiles[i];
		}
		wl_list_insert(&config->answers, &answer->link);
		answer->good = run(config, layout, answer);
	}
	for (int i = 0; answer->good && i < answer->count; i++) {
		boxes[i] = answer->rows[i].box;
	}
	return answer->good;
}
