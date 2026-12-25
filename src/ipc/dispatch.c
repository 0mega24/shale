// SPDX-License-Identifier: BSD-2-Clause
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/log.h>

#include "input/input_devices.h"
#include "ipc.h"
#include "strbuf.h"

static struct ipc_response resp_ok(char *payload) {
	return (struct ipc_response){.ok = true, .payload = payload};
}

static struct ipc_response resp_err(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static struct ipc_response resp_err(const char *fmt, ...) {
	char *buf = shale_xmalloc(256);
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, 256, fmt, ap);
	va_end(ap);
	return (struct ipc_response){.payload = buf};
}

/* The error of a command that can never work, as in a bind with a typing mistake. */
static struct ipc_response wrong_words(struct ipc_response error) {
	error.wrong_words = true;
	return error;
}

static struct ipc_response exec_node(struct shale_server *server,
				     const struct ipc_action_command *cmd) {
	char err[256];
	return ipc_exec_node(server, cmd, err, sizeof(err)) ? resp_ok(NULL) : resp_err("%s", err);
}

/* The rest of the command is for the subspace that then has the focus. */
static struct ipc_response focus_subspace(struct shale_server *server, shale_id *target,
					  const struct ipc_action *act) {
	*target = ipc_selector_resolve_subspace(server, &act->sel);
	if (*target == 0) {
		return resp_err("no such subspace");
	}
	if (!shale_focus_subspace(server, *target)) {
		return resp_err("the monitor is not in use");
	}
	*target = shale_focused_subspace(server);
	return resp_ok(NULL);
}

static struct ipc_response swap_subspace(struct shale_server *server, shale_id target,
					 const struct ipc_action *act) {
	shale_id other = ipc_selector_resolve_subspace(server, &act->sel);
	char err[256];
	if (!shale_swap_subspaces(server, target, other, err, sizeof(err))) {
		return resp_err("%s", err);
	}
	return resp_ok(NULL);
}

/* next and prev: between monocle and the layout of the config. */
static struct ipc_response set_layout(struct shale_server *server, shale_id target,
				      const struct ipc_action *act) {
	const struct shale_subspace_settings *config =
	    &shale_subspace_find(&server->model, target)->settings;
	const char *custom_layout = act->str;
	int layout = SHALE_LAYOUT_MONOCLE;
	bool steps = strcmp(act->str, "next") == 0 || strcmp(act->str, "prev") == 0;
	if (steps && shale_subspace_is_monocle(server, target)) {
		custom_layout = config->custom_layout;
		layout = (int)config->layout;
		layout = layout != SHALE_LAYOUT_MONOCLE ? layout : SHALE_LAYOUT_TREE;
	} else if (!steps && !ipc_value_of(ipc_layouts, act->str, &layout)) {
		layout = SHALE_LAYOUT_CUSTOM;
	}
	if (layout == SHALE_LAYOUT_CUSTOM && !shale_lua_has_layout(server, custom_layout)) {
		return resp_err("no layout '%s'%s", custom_layout,
				ipc_renamed("layout", custom_layout));
	}
	shale_subspace_set_layout(&server->model, target, (enum shale_subspace_layout)layout,
				  custom_layout);
	shale_events_changed(server, SHALE_EVENTS_SUBSPACES);
	shale_placement_relayout(server);
	return resp_ok(NULL);
}

static struct ipc_response move_view(struct shale_server *server, shale_id target,
				     const struct ipc_action *act) {
	if (!shale_subspace_is_canvas(server, target)) {
		return resp_err("only a canvas has a view to move");
	}
	/* Shares of what the sizes of the windows are shares of, so a whole view goes to the next
	 * one. */
	const struct shale_span_place *span =
	    &server->model.now.subspaces[shale_id_row(target)].span;
	if (!shale_tree_move_view(server, target,
				  (struct shale_ipoint){(int)lround(act->d1 * span->unit),
							(int)lround(act->d2 * span->view.height)},
				  false)) {
		return resp_err("the view does not move");
	}
	return resp_ok(NULL);
}

static struct ipc_response add_spacer(struct shale_server *server, shale_id target,
				      const struct ipc_action *act) {
	shale_placement_open(server, target);
	/* The default is the focused cell of the target. */
	bool own_cell = act->sel.ref == SEL_FOCUSED && target != shale_focused_subspace(server);
	struct shale_node_ref cell = {0};
	if (!own_cell) {
		cell = ipc_selector_resolve_node(server, &act->sel);
	}
	if (cell.id == 0 && !own_cell && shale_subspace_shows_tiles(server, target)) {
		return resp_err("no matching node");
	}
	if (!shale_tree_insert_spacer(server, target, cell)) {
		return resp_err("no room for an empty cell beside that node");
	}
	return resp_ok(NULL);
}

static struct ipc_response exec_subspace(struct shale_server *server,
					 const struct ipc_action_command *cmd) {
	if (server->focused_monitor == 0) {
		return resp_err("no subspace: no monitor is connected");
	}
	shale_id target = ipc_selector_resolve_subspace(server, &cmd->target);
	struct ipc_response result = resp_ok(NULL);
	for (int i = 0; i < cmd->action_count && result.ok; i++) {
		const struct ipc_action *act = &cmd->actions[i];
		if (target == 0 && act->kind != SACT_FOCUS) {
			return resp_err("no such subspace");
		}
		switch ((enum ipc_subspace_action_kind)act->kind) {
		case SACT_FOCUS:
			result = focus_subspace(server, &target, act);
			break;
		case SACT_SWAP:
			result = swap_subspace(server, target, act);
			break;
		case SACT_LAYOUT:
			result = set_layout(server, target, act);
			break;
		case SACT_MOVE_VIEW:
			result = move_view(server, target, act);
			break;
		case SACT_ADD_SPACER:
			result = add_spacer(server, target, act);
			break;
		}
	}
	return result;
}

/* shalec monitor, in four steps. A step that refuses ends the command. */
struct monitor_run {
	struct shale_server *server;
	const struct ipc_action_command *cmd;
	struct shale_output *output;
	shale_id m;
	struct shale_output_config config;
	bool sets_output, acts_on_monitor;
};

/* The settings of the output are applied together. */
static struct ipc_response collect_output_config(struct monitor_run *run) {
	for (int i = 0; i < run->cmd->action_count; i++) {
		const struct ipc_action *act = &run->cmd->actions[i];
		switch ((enum ipc_monitor_action_kind)act->kind) {
		case MACT_MODE:
			if (!shale_output_parse_mode(act->str, &run->config)) {
				return resp_err("invalid mode '%s'", act->str);
			}
			run->sets_output = true;
			break;
		case MACT_SCALE:
			run->config.has_scale = true;
			run->config.scale = act->d1;
			run->sets_output = true;
			break;
		case MACT_POS:
			run->config.has_position = true;
			run->config.x = (int)act->d1;
			run->config.y = (int)act->d2;
			run->sets_output = true;
			break;
		case MACT_TRANSFORM:
			run->config.has_transform = true;
			run->config.transform = (enum wl_output_transform)act->ivalue;
			run->sets_output = true;
			break;
		case MACT_VRR:
			run->config.has_vrr = true;
			run->config.vrr = (enum shale_vrr)act->ivalue;
			run->sets_output = true;
			break;
		case MACT_ENABLED:
			run->config.has_enabled = true;
			run->config.enabled = act->ivalue != 0;
			run->sets_output = true;
			break;
		case MACT_PRIMARY:
		case MACT_MIRROR:
		case MACT_AWAKE:
			break; /* the next steps do these */
		default:
			run->acts_on_monitor = true;
			break;
		}
	}
	if (run->config.has_enabled && !run->config.enabled && run->acts_on_monitor) {
		return resp_err("--enabled false cannot be combined with "
				"logical monitor actions");
	}
	if (run->config.has_enabled && !run->config.enabled &&
	    (run->config.has_mode || run->config.has_scale || run->config.has_transform ||
	     run->config.has_position || run->config.has_vrr)) {
		return resp_err("--enabled false cannot be combined with other "
				"monitor settings");
	}
	return resp_ok(NULL);
}

static struct ipc_response configure_output(struct monitor_run *run) {
	if (!run->sets_output) {
		return resp_ok(NULL);
	}
	if (run->output == NULL) {
		return resp_err("no such monitor");
	}
	if (run->config.has_vrr && run->config.vrr != SHALE_VRR_OFF &&
	    !run->output->wlr_output->adaptive_sync_supported) {
		return resp_err("%s has no variable refresh rate", run->output->wlr_output->name);
	}
	char err[256];
	bool was_unbound = run->output->monitor == 0;
	if (was_unbound && run->config.has_enabled && run->config.enabled) {
		struct shale_output_config all;
		shale_lua_output_config(run->output, &all);
		all.has_vrr = false; /* it can be set while the output is off */
		shale_output_config_merge(&all, &run->config);
		run->config = all;
	}
	if (!shale_output_configure(run->server, run->output, &run->config, err, sizeof(err))) {
		return resp_err("%s", err);
	}
	if (was_unbound && run->output->monitor != 0) {
		shale_lua_output_bound(run->output);
	}
	shale_placement_take_monitors(run->server);
	run->m = run->output->monitor;
	return resp_ok(NULL);
}

/* --mirror and --primary */
static struct ipc_response apply_mirror_and_primary(struct monitor_run *run) {
	for (int i = 0; i < run->cmd->action_count; i++) {
		const struct ipc_action *act = &run->cmd->actions[i];
		if (act->kind == MACT_MIRROR) {
			char err[256];
			if (act->ivalue == 0) {
				if (run->output == NULL) {
					return resp_err("no such monitor");
				}
				shale_output_unmirror(run->server, run->output);
			} else if (!shale_output_mirror(
				       run->server, run->output,
				       ipc_selector_resolve_output(run->server, &act->sel), err,
				       sizeof(err))) {
				return resp_err("%s", err);
			}
			run->m = run->output != NULL ? run->output->monitor : 0;
		} else if (act->kind == MACT_PRIMARY) {
			run->output = shale_monitor_output(run->server, run->m);
			if (run->output == NULL || run->output->mirror_source != NULL) {
				return resp_err("only a connected, unmirrored "
						"monitor can be primary");
			}
			shale_monitor_make_primary(run->server, run->m);
		}
	}
	return resp_ok(NULL);
}

/* Off until the next input, or on. */
static struct ipc_response set_awake(struct shale_output *output, bool awake) {
	if (output == NULL) {
		return resp_err("no such monitor");
	}
	if (!shale_output_in_use(output)) {
		return resp_err("%s is not enabled", output->wlr_output->name);
	}
	if (awake) {
		shale_output_set_power(output, true);
	} else {
		shale_output_sleep(output);
	}
	/* Also when it was off already, by a power client. */
	output->sleeps_until_input = !awake;
	return resp_ok(NULL);
}

/* shalec monitor all */
static struct ipc_response act_on_all_monitors(struct shale_server *server,
					       const struct ipc_action_command *cmd) {
	for (int i = 0; i < cmd->action_count; i++) {
		if (cmd->actions[i].kind != MACT_AWAKE) {
			return wrong_words(resp_err("'all' goes only with --awake"));
		}
	}
	for (int i = 0; i < cmd->action_count; i++) {
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			if (shale_output_in_use(output)) {
				set_awake(output, cmd->actions[i].ivalue != 0);
			}
		}
	}
	return resp_ok(NULL);
}

static struct ipc_response act_on_monitor(struct monitor_run *run) {
	if (run->m == 0 && run->acts_on_monitor) {
		return resp_err("no such monitor");
	}
	for (int i = 0; i < run->cmd->action_count; i++) {
		const struct ipc_action *act = &run->cmd->actions[i];
		switch ((enum ipc_monitor_action_kind)act->kind) {
		case MACT_FOCUS: {
			shale_id target = run->m;
			if (act->sel.present) {
				target = ipc_selector_resolve_monitor(run->server, &act->sel);
			}
			if (target == 0) {
				return resp_err("no such monitor");
			}
			/* The end of a swipe takes the focus back. */
			shale_workspace_change_finish(run->server);
			if (!shale_focus_monitor(run->server, target)) {
				return resp_err("the monitor is not in use");
			}
			run->m = shale_focused_monitor(run->server);
			break;
		}
		case MACT_RENAME:
			shale_monitor_rename(run->server, run->m, act->str);
			shale_placement_update(run->server); /* a line can name it now */
			break;
		case MACT_ZOOM: {
			struct shale_output *zoomed = shale_monitor_output(run->server, run->m);
			if (zoomed == NULL) {
				return resp_err("the monitor is not in use");
			}
			const char *wrong = act->d1 > 0 ? shale_zoom_set(zoomed, act->d1)
							: shale_zoom_step(zoomed, act->ivalue);
			if (wrong != NULL) {
				return resp_err("%s", wrong);
			}
			break;
		}
		case MACT_AWAKE: {
			struct ipc_response answer = set_awake(run->output, act->ivalue != 0);
			if (!answer.ok) {
				return answer;
			}
			break;
		}
		case MACT_MODE:
		case MACT_SCALE:
		case MACT_POS:
		case MACT_TRANSFORM:
		case MACT_VRR:
		case MACT_ENABLED:
		case MACT_PRIMARY:
		case MACT_MIRROR:
			break; /* the steps before did these */
		}
	}
	return resp_ok(NULL);
}

static struct ipc_response exec_monitor(struct shale_server *server,
					const struct ipc_action_command *cmd) {
	static struct ipc_response (*const steps[])(struct monitor_run *) = {
	    collect_output_config, configure_output, apply_mirror_and_primary, act_on_monitor};
	struct shale_output *output = ipc_selector_resolve_output(server, &cmd->target);
	if (output == NULL && cmd->target.ref == SEL_NAME && cmd->target.parents == 0 &&
	    strcmp(cmd->target.name, "all") == 0) {
		return act_on_all_monitors(server, cmd);
	}
	struct monitor_run run = {
	    .server = server,
	    .cmd = cmd,
	    .output = output,
	    .m = ipc_selector_resolve_monitor(server, &cmd->target),
	};
	struct ipc_response answer = resp_ok(NULL);
	for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]) && answer.ok; i++) {
		answer = steps[i](&run);
	}
	return answer;
}

/* The windows of the workspace on all its monitors, without the protected and the sticky ones. The
 * focused one is the last, so that the focus does not go through the others. */
static struct ipc_response clear_workspace(struct shale_server *server, const char *name,
					   bool close) {
	shale_id workspace = shale_subspace_workspace(server, shale_placement_find(server, name));
	struct shale_toplevel *toplevel, *next, *focused = NULL;
	int done = 0, kept = 0;
	wl_list_for_each_safe(toplevel, next, &server->capture_toplevels, capture_link) {
		shale_id d = shale_toplevel_subspace(toplevel);
		if (d == 0 || shale_subspace_workspace(server, d) != workspace ||
		    shale_toplevel_window(toplevel)->sticky || (!close && toplevel->minimized)) {
			continue;
		}
		if (toplevel->flags & SHALE_WINDOW_FLAG_PROTECTED) {
			kept++;
			continue;
		}
		done++;
		if (close) {
			shale_toplevel_close(toplevel);
		} else if (shale_toplevel_is_focused(server, toplevel)) {
			focused = toplevel;
		} else {
			shale_toplevel_set_minimized(toplevel, true);
		}
	}
	if (focused != NULL) {
		shale_toplevel_set_minimized(focused, true);
	}
	if (done > 0) {
		return resp_ok(NULL);
	}
	return kept > 0 ? resp_err("each window of the workspace '%s' is protected and stays", name)
			: resp_err("the workspace '%s' has no window to %s", name,
				   close ? "close" : "minimize");
}

static struct ipc_response exec_workspace(struct shale_server *server,
					  const struct ipc_action_command *cmd) {
	for (int i = 0; i < cmd->action_count; i++) {
		const struct ipc_action *act = &cmd->actions[i];
		const char *word = act->str, *found = word;
		bool forward = strcmp(word, "next") == 0, last = strcmp(word, "last") == 0,
		     steps = forward || last || strcmp(word, "prev") == 0;
		if (word[0] == '\0') {
			found = shale_subspace_name(server, shale_focused_subspace(server));
		} else if (last) {
			shale_id d = shale_placement_last_subspace(server);
			found = d != 0 ? shale_subspace_name(server, d) : NULL;
		} else if (steps) {
			found = shale_workspace_name_beside(server, forward);
		}
		if (found == NULL) {
			return resp_err("there is no %s workspace", word);
		}
		char name[SHALE_NAME_SIZE]; /* a show can change the list */
		snprintf(name, sizeof(name), "%s", found);
		shale_id d = shale_placement_find(server, name);
		if (d == 0) {
			return resp_err("no such workspace '%s'", name);
		}
		if (act->kind == WACT_CLOSE || act->kind == WACT_MINIMIZE) {
			struct ipc_response answer =
			    clear_workspace(server, name, act->kind == WACT_CLOSE);
			if (!answer.ok) {
				return answer;
			}
			continue;
		}
		if (act->kind == WACT_SHOW || steps) {
			shale_workspace_show_all(server, name);
		}
		if (act->kind == WACT_FOCUS && !shale_focus_subspace(server, d)) {
			return resp_err("the monitor is not in use");
		}
	}
	return resp_ok(NULL);
}

static struct ipc_response exec_query(struct shale_server *server,
				      const struct ipc_query_command *cmd) {
	shale_id scope_m = 0;
	shale_id scope_d = 0;
	if (cmd->has_m_sel) {
		scope_m = ipc_selector_resolve_monitor(server, &cmd->m_sel);
		if (scope_m == 0) {
			return resp_err("no such monitor");
		}
	}
	if (cmd->has_w_sel) {
		scope_d = ipc_selector_resolve_subspace(server, &cmd->w_sel);
		if (scope_d == 0 ||
		    (scope_m != 0 && shale_subspace_monitor(server, scope_d) != scope_m)) {
			return resp_err("no such workspace");
		}
	}
	shale_id d = shale_focused_subspace(server);
	if (scope_m != 0) {
		d = shale_monitor_subspace(server, scope_m);
	}
	if (scope_d != 0) {
		d = scope_d;
	}
	struct shale_node_ref scope_node = shale_subspace_find_root(&server->model, d);
	if (cmd->has_n_sel) {
		scope_node = ipc_selector_resolve_part(server, &cmd->n_sel);
		shale_id node_d = shale_node_ref_subspace(server, scope_node);
		if (scope_node.id == 0 || (scope_d != 0 && node_d != scope_d) ||
		    (scope_m != 0 && shale_subspace_monitor(server, node_d) != scope_m)) {
			return resp_err("no such node");
		}
	}

	if (cmd->tree) {
		return resp_ok(ipc_json_tree(server, scope_node));
	}
	if (cmd->devices) {
		return resp_ok(ipc_json_devices(server));
	}
	if (cmd->layer_surfaces) {
		return resp_ok(ipc_json_layer_surfaces(server, scope_m));
	}
	if (cmd->blur) {
		return resp_ok(ipc_json_blur(server));
	}
	if (cmd->effects) {
		return resp_ok(ipc_json_effects(server, d));
	}
	if (cmd->perf) {
		return resp_ok(ipc_json_perf(server));
	}
	return resp_err("query requires at least one flag");
}

bool ipc_has_animation(struct shale_server *server, const char *name) {
	struct shale_anim_profile_def def;
	return name[0] == '\0' || shale_anim_profile_store_get(server, name, &def);
}

static struct ipc_response exec_rule(struct shale_server *server,
				     const struct ipc_rule_command *cmd) {
	char animation[64];
	switch (cmd->verb) {
	case RULE_ADD:
		if (shale_rule_option_value(cmd->options_raw, animation, sizeof(animation),
					    "animation") &&
		    !ipc_has_animation(server, animation)) {
			return resp_err("no animation '%s'%s", animation,
					ipc_renamed("animation", animation));
		}
		shale_rule_add(server, cmd->pattern, cmd->options_raw);
		shale_rule_effects_apply_all(server);
		return resp_ok(NULL);
	case RULE_REMOVE:
		if (strcmp(cmd->remove_arg, "all") == 0) {
			shale_rule_remove_all(server);
			shale_rule_effects_apply_all(server);
			return resp_ok(NULL);
		} else {
			uint32_t index;
			if (!ipc_parse_id(cmd->remove_arg, 10, &index) ||
			    !shale_rule_remove(server, index)) {
				return resp_err("no such rule '%s'", cmd->remove_arg);
			}
			shale_rule_effects_apply_all(server);
			return resp_ok(NULL);
		}
	case RULE_LIST: {
		struct strbuf sb;
		sb_init(&sb);
		struct shale_rule *rule;
		wl_list_for_each(rule, &server->rules.rules, link) {
			sb_appendf(&sb, "%u: %s %s\n", rule->index, rule->pattern, rule->options);
		}
		return resp_ok(sb.data);
	}
	}
	return resp_err("unknown rule verb");
}

static struct ipc_response exec_config_device(struct shale_server *server,
					      const struct ipc_config_command *cmd) {
	char key[SHALE_SCOPED_KEY_SIZE];
	char err[384];
	shale_config_device_key(key, cmd->device, cmd->key);
	const char *value = "";
	if (cmd->has_value) {
		value = cmd->value;
	}
	if (!shale_config_check((struct shale_config_kv){key, value}, err, sizeof(err))) {
		return wrong_words(resp_err("%s", err));
	}
	if (cmd->has_value) {
		if (!shale_input_map_check(server, cmd->device,
					   (struct shale_config_kv){cmd->key, value}, err,
					   sizeof(err))) {
			return resp_err("%s", err);
		}
		if (!shale_config_set(server, key, value)) {
			return resp_err("the keyboard settings of '%s' do not produce a "
					"valid keymap (%s '%s')",
					cmd->device, strrchr(key, '.') + 1, value);
		}
		return resp_ok(NULL);
	}
	const struct shale_config_device device =
	    shale_input_find_config_device(server, cmd->device);
	return resp_ok(strdup(shale_config_get_for_device(server, device, cmd->key)));
}

/* A monitor or a subspace that a setting is for; 0 and 0: for all. */
struct config_scope {
	shale_id m, d;
};

static struct ipc_response set_scoped_config(struct shale_server *server,
					     const struct ipc_config_command *cmd,
					     struct config_scope scope) {
	struct shale_config_kv kv = {cmd->key, cmd->value};
	bool set = scope.m != 0 ? shale_config_set_for_monitor(server, scope.m, kv, false)
				: shale_config_set_for_subspace(server, scope.d, kv, false);
	if (!set) {
		return resp_err("invalid input configuration");
	}
	shale_placement_relayout(server); /* a workspace can be on several */
	if (strncmp(cmd->key, "underscan.", 10) == 0) {
		shale_layer_configure_all(server);
	}
	struct shale_output *output = scope.m != 0 ? shale_monitor_output(server, scope.m) : NULL;
	if (output != NULL && strcmp(cmd->key, "tilt") == 0) {
		shale_tilt_configure(output);
	}
	if (output != NULL &&
	    (strcmp(cmd->key, "hdr") == 0 || strcmp(cmd->key, "sdr_brightness") == 0)) {
		shale_hdr_configure(output);
	}
	if (strncmp(cmd->key, "blur.", 5) == 0) {
		shale_fx_blur_configure(server);
	}
	shale_effects_apply_all(server);
	return resp_ok(NULL);
}

static struct ipc_response set_config(struct shale_server *server,
				      const struct ipc_config_command *cmd,
				      struct config_scope scope) {
	char err[128], key[SHALE_SCOPED_KEY_SIZE];
	snprintf(key, sizeof(key), "%s%s",
		 scope.m != 0	? "monitor:0:"
		 : scope.d != 0 ? "workspace:0:"
				: "",
		 cmd->key);
	if (!shale_config_check((struct shale_config_kv){key, cmd->value}, err, sizeof(err))) {
		return wrong_words(resp_err("%s", err));
	}
	int built_in;
	if (strcmp(cmd->key, "layout.default") == 0 &&
	    !ipc_value_of(ipc_layouts, cmd->value, &built_in) &&
	    !shale_lua_has_layout(server, cmd->value)) {
		return wrong_words(
		    resp_err("no layout '%s'%s", cmd->value, ipc_renamed("layout", cmd->value)));
	}
	if (shale_config_is_animation(cmd->key) && !ipc_has_animation(server, cmd->value)) {
		return wrong_words(resp_err("no animation '%s'%s", cmd->value,
					    ipc_renamed("animation", cmd->value)));
	}
	if (cmd->has_scope) {
		return set_scoped_config(server, cmd, scope);
	}
	if (!shale_config_set(server, cmd->key, cmd->value)) {
		return resp_err("the keyboard settings do not produce a valid keymap (%s '%.128s')",
				cmd->key, cmd->value);
	}
	if (strcmp(cmd->key, "xwayland.enabled") == 0 && !shale_xwayland_update(server)) {
		return resp_err("failed to update xwayland");
	}
	shale_config_applied(server, cmd->key);
	return resp_ok(NULL);
}

static struct ipc_response exec_config(struct shale_server *server,
				       const struct ipc_config_command *cmd) {
	if (cmd->device[0] != '\0') {
		return exec_config_device(server, cmd);
	}
	struct config_scope scope = {0};
	if (cmd->has_scope && cmd->scope_is_monitor) {
		scope.m = ipc_selector_resolve_monitor(server, &cmd->scope);
		if (scope.m == 0) {
			return resp_err("no such monitor");
		}
	} else if (cmd->has_scope) {
		scope.d = ipc_selector_resolve_subspace(server, &cmd->scope);
		if (scope.d == 0) {
			return resp_err("no such workspace");
		}
	}
	if (cmd->has_value) {
		return set_config(server, cmd, scope);
	}
	const char *value;
	if (scope.m != 0) {
		value = shale_config_get_for_monitor(server, scope.m, cmd->key);
	} else if (scope.d != 0) {
		value = shale_config_get_for_subspace(server, scope.d, cmd->key);
	} else {
		value = shale_config_get(server, cmd->key);
	}
	return value != NULL ? resp_ok(strdup(value))
			     : wrong_words(resp_err("unknown config key '%s'", cmd->key));
}

static struct ipc_response exec_wm(struct shale_server *server, const struct ipc_wm_command *cmd) {
	switch (cmd->verb) {
	case WM_QUIT:
		wl_display_terminate(server->wl_display);
		return resp_ok(NULL);
	case WM_BIND: {
		char *argv[SHALE_MAX_BIND_ARGS];
		for (int i = 0; i < cmd->command_argc; i++) {
			argv[i] = (char *)cmd->command_argv[i];
		}
		if (cmd->options.while_locked && !shale_binding_can_run_locked(cmd->combo)) {
			return resp_err("--while-locked is for one key with its modifiers, not for "
					"'%s'",
					cmd->combo);
		}
		char bind_err[256];
		if (!shale_bindings_add(server, cmd->combo, argv, cmd->command_argc, bind_err,
					sizeof(bind_err))) {
			return resp_err("%s", bind_err);
		}
		shale_bindings_find(server, cmd->combo)->options = cmd->options;
		return resp_ok(NULL);
	}
	case WM_UNBIND:
		if (!shale_bindings_remove(server, cmd->arg)) {
			return resp_err("no such binding '%s'", cmd->arg);
		}
		return resp_ok(NULL);
	case WM_BINDS:
		return resp_ok(shale_bindings_list(server));
	case WM_KEYBOARD_LAYOUT: {
		char err[1024];
		return shale_keyboard_choose_layout(server, cmd->arg, err, sizeof(err))
			   ? resp_ok(NULL)
			   : resp_err("%s", err);
	}
	case WM_MAP_POSITION: {
		char err[512];
		return shale_input_map_move(server, (enum shale_map_target)cmd->value, cmd->device,
					    err, sizeof(err))
			   ? resp_ok(NULL)
			   : resp_err("%s", err);
	}
	case WM_STAY_AWAKE:
		shale_protocols_hold_awake(server, cmd->value == 2
						       ? !shale_protocols_held_by_command(server)
						       : cmd->value == 1);
		return resp_ok(NULL);
	}
	return resp_err("unknown wm verb");
}

static struct ipc_response exec_scratchpad(struct shale_server *server,
					   const struct ipc_scratchpad_command *cmd) {
	switch (cmd->verb) {
	case SCRATCH_TOGGLE:
		if (cmd->last) {
			shale_scratchpad_toggle_last(server);
		} else {
			const char *profile = NULL;
			if (cmd->has_profile) {
				profile = cmd->profile;
			}
			shale_scratchpad_toggle(server, profile);
		}
		return resp_ok(NULL);
	case SCRATCH_HIDE: {
		const char *profile = NULL;
		if (cmd->has_profile) {
			profile = cmd->profile;
		}
		shale_scratchpad_hide_all(server, profile);
		return resp_ok(NULL);
	}
	case SCRATCH_CYCLE:
		shale_scratchpad_cycle(server);
		return resp_ok(NULL);
	case SCRATCH_MOVE: {
		char err[256];
		const char *profile = cmd->has_profile ? cmd->profile : NULL;
		if (!shale_scratchpad_move(server, profile, err, sizeof(err))) {
			return resp_err("%s", err);
		}
		return resp_ok(NULL);
	}
	}
	return resp_err("unknown scratchpad verb");
}

static struct ipc_response exec_overview(struct shale_server *server,
					 const struct ipc_overview_command *cmd) {
	char err[256];
	if (cmd->verb == OVERVIEW_SELECT || cmd->verb == OVERVIEW_SEARCH) {
		bool ok;
		if (cmd->verb == OVERVIEW_SEARCH) {
			ok = shale_overview_set_search(server, cmd->search, err, sizeof(err));
		} else {
			ok = shale_overview_select(
			    server, ipc_selector_resolve_node(server, &cmd->target).window, err,
			    sizeof(err));
		}
		if (!ok) {
			return resp_err("%s", err);
		}
		return resp_ok(NULL);
	}
	if (cmd->verb == OVERVIEW_CLOSE) {
		shale_overview_close(server);
		return resp_ok(NULL);
	}
	if (cmd->verb == OVERVIEW_TOGGLE && server->overview.active &&
	    server->overview.phase != SHALE_OVERVIEW_CLOSING) {
		shale_overview_close(server);
		return resp_ok(NULL);
	}
	struct shale_overview_options options = {
	    .style = cmd->style[0] != '\0' ? cmd->style : NULL,
	    .filter = cmd->filter[0] != '\0' ? cmd->filter : NULL,
	    .reverse = cmd->reverse,
	};
	if (!shale_overview_open_with_options(server, &options, err, sizeof(err))) {
		return resp_err("%s", err);
	}
	return resp_ok(NULL);
}

static struct ipc_response exec_subject(struct shale_server *server,
					const struct ipc_command *cmd) {
	switch (cmd->subject) {
	case SUBJ_NODE:
		return exec_node(server, &cmd->u.node);
	case SUBJ_SUBSPACE:
		return exec_subspace(server, &cmd->u.subspace);
	case SUBJ_MONITOR:
		return exec_monitor(server, &cmd->u.monitor);
	case SUBJ_WORKSPACE:
		return exec_workspace(server, &cmd->u.workspace);
	case SUBJ_QUERY:
		return exec_query(server, &cmd->u.query);
	case SUBJ_RULE:
		return exec_rule(server, &cmd->u.rule);
	case SUBJ_CONFIG:
		return exec_config(server, &cmd->u.config);
	case SUBJ_WM:
		return exec_wm(server, &cmd->u.wm);
	case SUBJ_OVERVIEW:
		return exec_overview(server, &cmd->u.overview);
	case SUBJ_SCRATCHPAD:
		return exec_scratchpad(server, &cmd->u.scratchpad);
	case SUBJ_LUA:
		return shale_lua_run_command(server, cmd->u.lua.name, cmd->u.lua.args,
					     cmd->u.lua.arg_count);
	}
	return resp_err("unknown subject");
}

struct ipc_response ipc_exec(struct shale_server *server, const struct ipc_command *cmd) {
	struct ipc_response response = exec_subject(server, cmd);
	if (server->check_model && !shale_model_check(server)) {
		shale_log_error("model: broken after a command");
		abort();
	}
	return response;
}

struct ipc_response shale_ipc_run(struct shale_server *server, int argc, char **argv) {
	struct ipc_command command;
	char error[256];
	if (!ipc_parse(argc, argv, &command, error, sizeof(error))) {
		return wrong_words(resp_err("%s", error));
	}
	return ipc_exec(server, &command);
}
