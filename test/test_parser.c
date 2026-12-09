// SPDX-License-Identifier: BSD-2-Clause
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ipc.h"

static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

static bool parse(char **argv, int argc, struct ipc_command *out) {
	char err[256];
	return ipc_parse(argc, argv, out, err, sizeof(err));
}

#define ARGV(...)                                                                                  \
	(char *[]) { __VA_ARGS__ }
#define NARGS(...) (sizeof((char *[]){__VA_ARGS__}) / sizeof(char *))

static void test_node_focus(void) {
	char *argv[] = {"node", "-f", "west"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.subject == SUBJ_NODE);
	CHECK(cmd.u.node.action_count == 1);
	CHECK(cmd.u.node.actions[0].kind == NACT_FOCUS);
	CHECK(cmd.u.node.actions[0].sel.ref == SEL_DIR);
	CHECK(cmd.u.node.actions[0].sel.dir == DIR_WEST);
}

static void test_node_selector_filters(void) {
	char *argv[] = {"node", "biggest.local.floating", "-t", "tiled"};
	struct ipc_command cmd;
	CHECK(parse(argv, 4, &cmd));
	CHECK(cmd.u.node.target.ref == SEL_BIGGEST);
	CHECK(cmd.u.node.target.local == true);
	CHECK(cmd.u.node.target.filter_count == 1);
	CHECK(cmd.u.node.target.filters[0].filt == FILT_FLOATING);
	CHECK(cmd.u.node.target.filters[0].negate == false);
	CHECK(cmd.u.node.actions[0].kind == NACT_STATE);
	CHECK(cmd.u.node.actions[0].ivalue == NODE_TILED);
}

static void test_node_negated_filter(void) {
	char *argv[] = {"node", "~floating", "-c"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.node.target.ref == SEL_FOCUSED);
	CHECK(cmd.u.node.target.filter_count == 1);
	CHECK(cmd.u.node.target.filters[0].filt == FILT_FLOATING);
	CHECK(cmd.u.node.target.filters[0].negate == true);
	CHECK(cmd.u.node.actions[0].kind == NACT_CLOSE);
}

static void test_node_negated_filter_bang(void) {
	char *argv[] = {"node", "next.local.leaf.!hidden.!scratch", "-f"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.node.target.ref == SEL_NEXT);
	CHECK(cmd.u.node.target.local == true);
	CHECK(cmd.u.node.target.filter_count == 3);
	CHECK(cmd.u.node.target.filters[0].filt == FILT_LEAF);
	CHECK(cmd.u.node.target.filters[0].negate == false);
	CHECK(cmd.u.node.target.filters[1].filt == FILT_HIDDEN);
	CHECK(cmd.u.node.target.filters[1].negate == true);
	CHECK(cmd.u.node.target.filters[2].filt == FILT_SCRATCH);
	CHECK(cmd.u.node.target.filters[2].negate == true);
}

static void test_node_flag_with_value(void) {
	char *argv[] = {"node", "-g", "sticky=on"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.node.actions[0].kind == NACT_FLAG);
	CHECK(strcmp(cmd.u.node.actions[0].str, "sticky") == 0);
	CHECK(cmd.u.node.actions[0].ivalue == 1);
}

static void test_node_flag_default_toggle(void) {
	char *argv[] = {"node", "-g", "urgent"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.node.actions[0].ivalue == 2);
}

static void test_node_move_resize(void) {
	char *argv[] = {"node", "-v", "10", "-20"};
	struct ipc_command cmd;
	CHECK(parse(argv, 4, &cmd));
	CHECK(cmd.u.node.actions[0].kind == NACT_MOVE);
	CHECK(cmd.u.node.actions[0].d1 == 10);
	CHECK(cmd.u.node.actions[0].d2 == -20);

	char *argv2[] = {"node", "-z", "left", "5", "6"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 5, &cmd2));
	CHECK(cmd2.u.node.actions[0].kind == NACT_RESIZE);
	CHECK(strcmp(cmd2.u.node.actions[0].str, "left") == 0);
}

static void test_node_multi_action(void) {
	char *argv[] = {"node", "-f", "east", "-t", "floating", "-E"};
	struct ipc_command cmd;
	CHECK(parse(argv, 6, &cmd));
	CHECK(cmd.u.node.action_count == 3);
	CHECK(cmd.u.node.actions[0].kind == NACT_FOCUS);
	CHECK(cmd.u.node.actions[1].kind == NACT_STATE);
	CHECK(cmd.u.node.actions[2].kind == NACT_EQUALIZE);
}

static void test_node_presel_dir_and_insert_receptacle_flags(void) {
	char *argv[] = {"node", "-p", "east"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.node.actions[0].kind == NACT_PRESEL_DIR);
	CHECK(cmd.u.node.actions[0].d1 == DIR_EAST);

	char *argv2[] = {"node", "-i"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 2, &cmd2));
	CHECK(cmd2.u.node.actions[0].kind == NACT_INSERT_RECEPTACLE);
}

static void test_node_split_even(void) {
	char *argv[] = {"node", "newest", "--split", "south", "3"};
	struct ipc_command cmd;
	CHECK(parse(argv, 5, &cmd));
	CHECK(cmd.subject == SUBJ_NODE);
	CHECK(cmd.u.node.target.ref == SEL_NEWEST);
	CHECK(cmd.u.node.actions[0].kind == NACT_SPLIT);
	CHECK(cmd.u.node.actions[0].ivalue == DIR_SOUTH);
	CHECK((int)cmd.u.node.actions[0].d1 == 3);

	char *bad[] = {"node", "--split", "sideways", "3"};
	struct ipc_command bad_cmd;
	CHECK(!parse(bad, 4, &bad_cmd));

	char *fractional[] = {"node", "--split", "south", "2.5"};
	CHECK(!parse(fractional, 4, &bad_cmd));

	char *huge[] = {"node", "--split", "south", "257"};
	CHECK(!parse(huge, 4, &bad_cmd));
}

static void test_desktop_layout(void) {
	char *argv[] = {"desktop", "-l", "monocle"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.subject == SUBJ_DESKTOP);
	CHECK(cmd.u.desktop.actions[0].kind == DACT_LAYOUT);
	CHECK(strcmp(cmd.u.desktop.actions[0].str, "monocle") == 0);
}

static void test_workspace_alias(void) {
	char *argv[] = {"workspace", "-f", "web"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.subject == SUBJ_DESKTOP);
	CHECK(cmd.u.desktop.actions[0].kind == DACT_FOCUS);
	CHECK(cmd.u.desktop.actions[0].sel.ref == SEL_NAME);
	CHECK(strcmp(cmd.u.desktop.actions[0].sel.name, "web") == 0);
}

static void test_focus_uses_command_target(void) {
	struct ipc_command cmd;
	char *desktop[] = {"desktop", "eDP-1/3", "-f"};
	CHECK(parse(desktop, 3, &cmd));
	CHECK(cmd.u.desktop.actions[0].sel.ref == SEL_NAME);
	CHECK(strcmp(cmd.u.desktop.actions[0].sel.name, "eDP-1/3") == 0);
	char *activate[] = {"desktop", "eDP-1/3", "-a"};
	CHECK(parse(activate, 3, &cmd));
	CHECK(strcmp(cmd.u.desktop.actions[0].sel.name, "eDP-1/3") == 0);
	char *node[] = {"node", "0x123", "-f"};
	CHECK(parse(node, 3, &cmd));
	CHECK(cmd.u.node.actions[0].sel.ref == cmd.u.node.target.ref);
	CHECK(strcmp(cmd.u.node.actions[0].sel.name, "0x123") == 0);
	char *override[] = {"desktop", "eDP-1/3", "-f", "eDP-1/2"};
	CHECK(parse(override, 4, &cmd));
	CHECK(strcmp(cmd.u.desktop.actions[0].sel.name, "eDP-1/2") == 0);
}

static void test_desktop_monitor_qualified_swap(void) {
	char *argv[] = {"desktop", "^2/2", "-s", "^1/3"};
	struct ipc_command cmd;
	CHECK(parse(argv, 4, &cmd));
	CHECK(cmd.subject == SUBJ_DESKTOP);
	CHECK(cmd.u.desktop.target.ref == SEL_NAME);
	CHECK(strcmp(cmd.u.desktop.target.name, "^2/2") == 0);
	CHECK(cmd.u.desktop.actions[0].kind == DACT_SWAP);
	CHECK(cmd.u.desktop.actions[0].sel.ref == SEL_NAME);
	CHECK(strcmp(cmd.u.desktop.actions[0].sel.name, "^1/3") == 0);
}

static void test_desktop_layout_cycle(void) {
	char *argv[] = {"desktop", "-l", "next"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.desktop.actions[0].kind == DACT_LAYOUT);
	CHECK(strcmp(cmd.u.desktop.actions[0].str, "next") == 0);

	char *argv2[] = {"desktop", "-l", "prev"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 3, &cmd2));
	CHECK(strcmp(cmd2.u.desktop.actions[0].str, "prev") == 0);
}

static void test_desktop_add_void(void) {
	char *argv[] = {"desktop", "--add-void", "focused"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.subject == SUBJ_DESKTOP);
	CHECK(cmd.u.desktop.actions[0].kind == DACT_ADD_VOID);
	CHECK(cmd.u.desktop.actions[0].sel.ref == SEL_FOCUSED);
}

static void test_desktop_invalid_layout(void) {
	char *argv[] = {"desktop", "-l", "bogus"};
	struct ipc_command cmd;
	CHECK(!parse(argv, 3, &cmd));
}

static void test_monitor_pos_and_mode(void) {
	char *argv[] = {"monitor", "--pos", "100,200"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.monitor.actions[0].kind == MACT_POS);
	CHECK(cmd.u.monitor.actions[0].x == 100);
	CHECK(cmd.u.monitor.actions[0].y == 200);

	char *argv2[] = {"monitor", "--mode", "1920x1080@60"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 3, &cmd2));
	CHECK(cmd2.u.monitor.actions[0].kind == MACT_MODE);
}

static void test_monitor_transform_and_enabled(void) {
	const char *names[] = {"normal",  "0",		"90",	       "180",	     "270",
			       "flipped", "flipped-90", "flipped-180", "flipped-270"};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		char *argv[] = {"monitor", "--transform", (char *)names[i]};
		struct ipc_command cmd;
		CHECK(parse(argv, 3, &cmd));
		CHECK(cmd.u.monitor.actions[0].kind == MACT_TRANSFORM);
	}

	char *enabled[] = {"monitor", "--enabled", "false"};
	struct ipc_command enabled_cmd;
	CHECK(parse(enabled, 3, &enabled_cmd));
	CHECK(enabled_cmd.u.monitor.actions[0].kind == MACT_ENABLED);
	CHECK(!enabled_cmd.u.monitor.actions[0].enabled);

	char *bad_transform[] = {"monitor", "--transform", "45"};
	struct ipc_command bad_transform_cmd;
	CHECK(!parse(bad_transform, 3, &bad_transform_cmd));
	char *bad_enabled[] = {"monitor", "--enabled", "yes"};
	struct ipc_command bad_enabled_cmd;
	CHECK(!parse(bad_enabled, 3, &bad_enabled_cmd));
	char *bad_scale[] = {"monitor", "--scale", "2junk"};
	struct ipc_command bad_scale_cmd;
	CHECK(!parse(bad_scale, 3, &bad_scale_cmd));
	char *fractional_scale[] = {"monitor", "--scale", "1.25"};
	struct ipc_command fractional_scale_cmd;
	CHECK(parse(fractional_scale, 3, &fractional_scale_cmd));
	CHECK(fractional_scale_cmd.u.monitor.actions[0].kind == MACT_SCALE);
	CHECK(fractional_scale_cmd.u.monitor.actions[0].scale == 1.25);
	char *small_scale[] = {"monitor", "--scale", "0.25"};
	struct ipc_command small_scale_cmd;
	CHECK(!parse(small_scale, 3, &small_scale_cmd));
	char *large_scale[] = {"monitor", "--scale", "9"};
	struct ipc_command large_scale_cmd;
	CHECK(!parse(large_scale, 3, &large_scale_cmd));
	char *nan_scale[] = {"monitor", "--scale", "nan"};
	struct ipc_command nan_scale_cmd;
	CHECK(!parse(nan_scale, 3, &nan_scale_cmd));
}

static void test_monitor_add_desktops(void) {
	char *argv[] = {"monitor", "-a", "web", "chat", "-n", "eDP-1"};
	struct ipc_command cmd;
	CHECK(parse(argv, 6, &cmd));
	CHECK(cmd.u.monitor.actions[0].kind == MACT_ADD_DESKTOPS);
	CHECK(cmd.u.monitor.actions[0].name_count == 2);
	CHECK(strcmp(cmd.u.monitor.actions[0].names[0], "web") == 0);
	CHECK(strcmp(cmd.u.monitor.actions[0].names[1], "chat") == 0);
	CHECK(cmd.u.monitor.actions[1].kind == MACT_RENAME);
}

static void test_monitor_bspwm_desktop_ring(void) {
	char *argv[] = {"monitor", "eDP-1", "-d", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0"};
	struct ipc_command cmd;
	CHECK(parse(argv, 13, &cmd));
	CHECK(cmd.subject == SUBJ_MONITOR);
	CHECK(cmd.u.monitor.target.ref == SEL_NAME);
	CHECK(strcmp(cmd.u.monitor.target.name, "eDP-1") == 0);
	CHECK(cmd.u.monitor.actions[0].kind == MACT_RESET_DESKTOPS);
	CHECK(cmd.u.monitor.actions[0].name_count == 10);
	CHECK(strcmp(cmd.u.monitor.actions[0].names[0], "1") == 0);
	CHECK(strcmp(cmd.u.monitor.actions[0].names[9], "0") == 0);
}

static void test_group_define_role(void) {
	char *argv[] = {"group", "-r", "laptop", "DEL:U2720Q:ABC123"};
	struct ipc_command cmd;
	CHECK(parse(argv, 4, &cmd));
	CHECK(cmd.subject == SUBJ_GROUP);
	CHECK(cmd.u.group.action_count == 1);
	CHECK(cmd.u.group.actions[0].kind == GACT_DEFINE_ROLE);
	CHECK(strcmp(cmd.u.group.actions[0].role_name, "laptop") == 0);
	CHECK(strcmp(cmd.u.group.actions[0].identity_or_policy, "DEL:U2720Q:ABC123") == 0);
}

static void test_group_policy_with_fallback(void) {
	char *argv[] = {"group",      "--policy", "laptop", "collapse",
			"--fallback", "laptop",	  "remote"};
	struct ipc_command cmd;
	CHECK(parse(argv, 7, &cmd));
	CHECK(cmd.u.group.action_count == 1);
	CHECK(cmd.u.group.actions[0].kind == GACT_ROLE_POLICY);
	CHECK(strcmp(cmd.u.group.actions[0].role_name, "laptop") == 0);
	CHECK(strcmp(cmd.u.group.actions[0].identity_or_policy, "collapse") == 0);
	CHECK(strcmp(cmd.u.group.actions[0].fallback_role, "remote") == 0);
}

static void test_group_fallback_alone(void) {
	char *argv[] = {"group", "--fallback", "laptop", "remote"};
	struct ipc_command cmd;
	CHECK(parse(argv, 4, &cmd));
	CHECK(cmd.u.group.action_count == 1);
	CHECK(cmd.u.group.actions[0].kind == GACT_ROLE_POLICY);
	CHECK(strcmp(cmd.u.group.actions[0].identity_or_policy, "") == 0);
	CHECK(strcmp(cmd.u.group.actions[0].fallback_role, "remote") == 0);
}

static void test_group_policy_invalid_value(void) {
	char *argv[] = {"group", "--policy", "laptop", "bogus_policy"};
	struct ipc_command cmd;
	char err[256];
	CHECK(!ipc_parse(4, argv, &cmd, err, sizeof(err)));
	CHECK(strlen(err) > 0);
}

static void test_group_define_group(void) {
	char *argv[] = {"group", "-g", "1", "laptop:1", "remote:1"};
	struct ipc_command cmd;
	CHECK(parse(argv, 5, &cmd));
	CHECK(cmd.u.group.action_count == 1);
	CHECK(cmd.u.group.actions[0].kind == GACT_DEFINE_GROUP);
	CHECK(strcmp(cmd.u.group.actions[0].group_name, "1") == 0);
	CHECK(cmd.u.group.actions[0].member_count == 2);
	CHECK(strcmp(cmd.u.group.actions[0].member_roles[0], "laptop") == 0);
	CHECK(strcmp(cmd.u.group.actions[0].member_desktops[0], "1") == 0);
	CHECK(strcmp(cmd.u.group.actions[0].member_roles[1], "remote") == 0);
	CHECK(strcmp(cmd.u.group.actions[0].member_desktops[1], "1") == 0);
}

static void test_group_define_group_bad_member(void) {
	char *argv[] = {"group", "-g", "1", "badmember"};
	struct ipc_command cmd;
	CHECK(!parse(argv, 4, &cmd));
}

static void test_group_activate(void) {
	char *argv[] = {"group", "-a", "1"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.subject == SUBJ_GROUP);
	CHECK(cmd.u.group.action_count == 1);
	CHECK(cmd.u.group.actions[0].kind == GACT_ACTIVATE);
	CHECK(strcmp(cmd.u.group.actions[0].group_name, "1") == 0);
}

static void test_group_reclaim(void) {
	char *argv[] = {"group", "-m", "laptop", "next"};
	struct ipc_command cmd;
	CHECK(parse(argv, 4, &cmd));
	CHECK(cmd.u.group.action_count == 1);
	CHECK(cmd.u.group.actions[0].kind == GACT_RECLAIM);
	CHECK(strcmp(cmd.u.group.actions[0].role_name, "laptop") == 0);
	CHECK(cmd.u.group.actions[0].sel.ref == SEL_NEXT);
}

static void test_group_unknown_flag(void) {
	char *argv[] = {"group", "--bogus"};
	struct ipc_command cmd;
	CHECK(!parse(argv, 2, &cmd));
}

static void test_query_requires_flag(void) {
	char *argv[] = {"query"};
	struct ipc_command cmd;
	CHECK(!parse(argv, 1, &cmd));
}

static void test_query_tree_with_scope(void) {
	char *argv[] = {"query", "-T", "-n", "focused"};
	struct ipc_command cmd;
	CHECK(parse(argv, 4, &cmd));
	CHECK(cmd.u.query.tree == true);
	CHECK(cmd.u.query.has_n_sel == true);
	CHECK(cmd.u.query.n_sel.ref == SEL_FOCUSED);
}

static void test_query_windows(void) {
	char *argv[] = {"query", "--windows", "-m", "focused"};
	struct ipc_command cmd;
	CHECK(parse(argv, 4, &cmd));
	CHECK(cmd.u.query.windows == true);
	CHECK(cmd.u.query.has_m_sel == true);
	CHECK(cmd.u.query.m_sel.ref == SEL_FOCUSED);
}

static void test_rule_add(void) {
	char *argv[] = {"rule", "-a", "Firefox", "desktop=web", "state=tiled"};
	struct ipc_command cmd;
	CHECK(parse(argv, 5, &cmd));
	CHECK(cmd.u.rule.verb == RULE_ADD);
	CHECK(strcmp(cmd.u.rule.pattern, "Firefox") == 0);
	CHECK(strcmp(cmd.u.rule.options_raw, "desktop=web state=tiled") == 0);
}

static void test_rule_remove_all(void) {
	char *argv[] = {"rule", "-r", "all"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.rule.verb == RULE_REMOVE);
	CHECK(strcmp(cmd.u.rule.remove_arg, "all") == 0);
}

static void test_config_get_set(void) {
	char *argv[] = {"config", "border_width"};
	struct ipc_command cmd;
	CHECK(parse(argv, 2, &cmd));
	CHECK(!cmd.u.config.has_value);
	CHECK(strcmp(cmd.u.config.key, "border_width") == 0);

	char *argv2[] = {"config", "border_width", "4"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 3, &cmd2));
	CHECK(cmd2.u.config.has_value);
	CHECK(strcmp(cmd2.u.config.value, "4") == 0);
}

static void test_config_scoped(void) {
	char *argv[] = {"config", "-m", "focused", "window_gap", "10"};
	struct ipc_command cmd;
	CHECK(parse(argv, 5, &cmd));
	CHECK(cmd.u.config.has_scope);
	CHECK(cmd.u.config.scope_is_monitor);
	CHECK(strcmp(cmd.u.config.key, "window_gap") == 0);
	CHECK(strcmp(cmd.u.config.value, "10") == 0);

	char *argv2[] = {"config", "-d", "focused", "window_gap", "11"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 5, &cmd2));
	CHECK(cmd2.u.config.has_scope);
	CHECK(!cmd2.u.config.scope_is_monitor);
	CHECK(strcmp(cmd2.u.config.key, "window_gap") == 0);
	CHECK(strcmp(cmd2.u.config.value, "11") == 0);
}

static void test_wm_verbs(void) {
	char *argv[] = {"wm", "-q"};
	struct ipc_command cmd;
	CHECK(parse(argv, 2, &cmd));
	CHECK(cmd.u.wm.verb == WM_QUIT);

	char *argv2[] = {"wm", "--binds"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 2, &cmd2));
	CHECK(cmd2.u.wm.verb == WM_BINDS);

	char *plain[] = {"wm", "--bind", "F9", "--", "true"};
	CHECK(parse(plain, 5, &cmd));
	CHECK(cmd.u.wm.repeat_delay_ms == -1 && cmd.u.wm.repeat_interval_ms == -1);
	char *partial[] = {"wm", "--bind", "F9", "--repeat-interval", "50", "--", "true"};
	CHECK(parse(partial, 7, &cmd));
	CHECK(cmd.u.wm.repeat_delay_ms == -1 && cmd.u.wm.repeat_interval_ms == 50);
	CHECK(cmd.u.wm.command_argc == 1 && strcmp(cmd.u.wm.command_argv[0], "true") == 0);
	char *both[] = {"wm", "--bind", "F9", "--repeat-delay", "0", "--repeat-interval",
			"9",  "--",	"a"};
	CHECK(parse(both, 9, &cmd));
	CHECK(cmd.u.wm.repeat_delay_ms == 0 && cmd.u.wm.repeat_interval_ms == 9);
	const char *bad_values[] = {"-1", "", "5x", "99999999999"};
	for (size_t i = 0; i < sizeof(bad_values) / sizeof(bad_values[0]); i++) {
		char *bad[] = {"wm", "--bind", "F9", "--repeat-delay", (char *)bad_values[i],
			       "--", "a"};
		CHECK(!parse(bad, 7, &cmd));
	}
	char *unknown[] = {"wm", "--bind", "F9", "--repeat", "5", "--", "a"};
	CHECK(!parse(unknown, 7, &cmd));
	char *no_cmd[] = {"wm", "--bind", "F9", "--repeat-delay", "5", "--"};
	CHECK(!parse(no_cmd, 6, &cmd));
}

static void test_scratchpad_toggle_last(void) {
	char *argv[] = {"scratchpad", "toggle", "last"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.scratchpad.verb == SCRATCH_TOGGLE);
	CHECK(cmd.u.scratchpad.last == true);
}

static void test_scratchpad_toggle_profile(void) {
	char *argv[] = {"scratchpad", "toggle", "music"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.scratchpad.has_profile == true);
	CHECK(strcmp(cmd.u.scratchpad.profile, "music") == 0);
}

static void test_scratchpad_promote(void) {
	char *argv[] = {"scratchpad", "promote", "last"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.scratchpad.verb == SCRATCH_PROMOTE);
	CHECK(cmd.u.scratchpad.last == true);

	char *argv2[] = {"scratchpad", "promote", "music"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 3, &cmd2));
	CHECK(cmd2.u.scratchpad.verb == SCRATCH_PROMOTE);
	CHECK(cmd2.u.scratchpad.has_profile == true);
	CHECK(strcmp(cmd2.u.scratchpad.profile, "music") == 0);
}

static void test_node_move_dir_and_drop(void) {
	char *argv[] = {"node", "-v", "west"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.node.action_count == 1);
	CHECK(cmd.u.node.actions[0].kind == NACT_MOVE_DIR);
	CHECK(cmd.u.node.actions[0].ivalue == DIR_WEST);

	char *argv2[] = {"node", "-v", "-20", "5"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 4, &cmd2));
	CHECK(cmd2.u.node.actions[0].kind == NACT_MOVE);
	CHECK(cmd2.u.node.actions[0].d1 == -20 && cmd2.u.node.actions[0].d2 == 5);

	char *argv3[] = {"node", "--drop", "east", "north", "-f"};
	struct ipc_command cmd3;
	CHECK(parse(argv3, 5, &cmd3));
	CHECK(cmd3.u.node.action_count == 2);
	CHECK(cmd3.u.node.actions[0].kind == NACT_DROP);
	CHECK(cmd3.u.node.actions[0].ivalue == SHALE_DROP_NORTH);
	CHECK(cmd3.u.node.actions[0].sel.ref == SEL_DIR);

	char *argv4[] = {"node", "-D", "0x2"};
	struct ipc_command cmd4;
	CHECK(parse(argv4, 3, &cmd4));
	CHECK(cmd4.u.node.actions[0].ivalue == SHALE_DROP_CENTER);

	char *argv5[] = {"node", "-D", "0x2", "diagonal"};
	struct ipc_command cmd5;
	CHECK(!parse(argv5, 4, &cmd5));
}

static void test_scratchpad_demote_move(void) {
	char *argv[] = {"scratchpad", "demote", "music"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.scratchpad.verb == SCRATCH_DEMOTE);
	CHECK(cmd.u.scratchpad.has_profile == true);
	CHECK(strcmp(cmd.u.scratchpad.profile, "music") == 0);

	char *argv2[] = {"scratchpad", "move"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 2, &cmd2));
	CHECK(cmd2.u.scratchpad.verb == SCRATCH_MOVE);
	CHECK(cmd2.u.scratchpad.has_profile == false);
}

static void test_easymotion_default_and_action_template(void) {
	char *argv[] = {"easymotion"};
	struct ipc_command cmd;
	CHECK(parse(argv, 1, &cmd));
	CHECK(cmd.subject == SUBJ_EASYMOTION);
	CHECK(strcmp(cmd.u.easymotion.action, "") == 0);

	char *argv2[] = {"easymotion", "node", "{}", "-c"};
	struct ipc_command cmd2;
	CHECK(parse(argv2, 4, &cmd2));
	CHECK(cmd2.subject == SUBJ_EASYMOTION);
	CHECK(strcmp(cmd2.u.easymotion.action, "node {} -c") == 0);
}

static void test_easymotion_rejects_long_action(void) {
	char long_arg[600];
	memset(long_arg, 'x', sizeof(long_arg) - 1);
	long_arg[sizeof(long_arg) - 1] = '\0';

	char *argv[] = {"easymotion", long_arg};
	struct ipc_command cmd;
	CHECK(!parse(argv, 2, &cmd));
}

static void test_overview_verbs(void) {
	char *toggle[] = {"overview"};
	struct ipc_command cmd;
	CHECK(parse(toggle, 1, &cmd));
	CHECK(cmd.subject == SUBJ_OVERVIEW);
	CHECK(cmd.u.overview.verb == OVERVIEW_TOGGLE);

	char *open[] = {"overview", "open"};
	CHECK(parse(open, 2, &cmd));
	CHECK(cmd.u.overview.verb == OVERVIEW_OPEN);

	char *close[] = {"overview", "close"};
	CHECK(parse(close, 2, &cmd));
	CHECK(cmd.u.overview.verb == OVERVIEW_CLOSE);

	char *options[] = {"overview",	      "open",	  "--mode", "switch",	 "--filter",
			   "current-desktop", "--layout", "grid",   "--reverse", "--action",
			   "node -f {}"};
	CHECK(parse(options, 11, &cmd));
	CHECK(strcmp(cmd.u.overview.mode, "switch") == 0);
	CHECK(strcmp(cmd.u.overview.filter, "current-desktop") == 0);
	CHECK(strcmp(cmd.u.overview.layout, "grid") == 0);
	CHECK(cmd.u.overview.reverse);
	CHECK(strcmp(cmd.u.overview.action, "node -f {}") == 0);
	char *workspaces[] = {"overview", "open", "--mode", "workspaces"};
	CHECK(parse(workspaces, 4, &cmd));
	CHECK(cmd.u.overview.verb == OVERVIEW_OPEN);
	CHECK(strcmp(cmd.u.overview.mode, "workspaces") == 0);

	char *bad[] = {"overview", "explode"};
	CHECK(!parse(bad, 2, &cmd));
	char *extra[] = {"overview", "open", "extra"};
	CHECK(!parse(extra, 3, &cmd));
}

static void test_subscribe_json_and_types(void) {
	char *argv[] = {"subscribe", "node_focus", "node_add", "--json"};
	struct ipc_command cmd;
	CHECK(parse(argv, 4, &cmd));
	CHECK(cmd.u.subscribe.json == true);
	CHECK(cmd.u.subscribe.event_type_count == 2);
	CHECK(strcmp(cmd.u.subscribe.event_types[0], "node_focus") == 0);

	char *bad[] = {"subscribe", "not_an_event"};
	CHECK(!parse(bad, 2, &cmd));
}

static void test_malformed_inputs(void) {
	struct ipc_command cmd;

	{
		char *argv[] = {"bogus_subject"};
		CHECK(!parse(argv, 1, &cmd));
	}
	{
		char *argv[] = {"node", "-d"};
		CHECK(!parse(argv, 2, &cmd));
	}
	{
		char *argv[] = {"node", "-g", "notaflag=on"};
		CHECK(!parse(argv, 3, &cmd));
	}
	{
		char *argv[] = {"node", "-t", "bogus_state"};
		CHECK(!parse(argv, 3, &cmd));
	}
	{
		char *argv[] = {"node", "-v", "1"};
		CHECK(!parse(argv, 2, &cmd));
	}
	{
		char *argv[] = {"node", "weird.modifier"};
		CHECK(!parse(argv, 2, &cmd));
	}
	{
		char *argv[] = {"rule"};
		CHECK(!parse(argv, 1, &cmd));
	}
	{
		char *argv[] = {"wm", "--nonsense"};
		CHECK(!parse(argv, 2, &cmd));
	}
	{
		char *argv[] = {"wm", "--load-state", "x"}; /* shale-w7x: load-state was removed */
		CHECK(!parse(argv, 3, &cmd));
	}
	{
		char *argv[] = {"wm", "-l", "x"};
		CHECK(!parse(argv, 3, &cmd));
	}
	{
		char *argv[] = {"scratchpad", "nonsense_verb"};
		CHECK(!parse(argv, 2, &cmd));
	}
	{
		char *argv[] = {(char *)NULL};
		CHECK(!parse(argv, 0, &cmd));
	}
}

/* shale-bf9.29: number arguments are checked; atof() took 'banana' as 0. */
static void test_node_number_arguments(void) {
	static const struct {
		char *argv[5];
		int argc;
		bool ok;
		const char *flag;
	} cases[] = {
	    {{"node", "-r", "0.3"}, 3, true, NULL},
	    {{"node", "-r", "banana"}, 3, false, "-r"},
	    {{"node", "-r", "5"}, 3, false, "-r"},
	    {{"node", "-r", "nan"}, 3, false, "-r"},
	    {{"node", "-r", "-0.1"}, 3, false, "-r"},
	    {{"node", "-o", "0.7"}, 3, true, NULL},
	    {{"node", "-o", "1.5"}, 3, false, "-o"},
	    {{"node", "-o", "0.5x"}, 3, false, "-o"},
	    {{"node", "-v", "10", "-20"}, 4, true, NULL},
	    {{"node", "-v", "10", "y"}, 4, false, "-v"},
	    {{"node", "-v", "1e30", "0"}, 4, false, "-v"},
	    {{"node", "-z", "left", "5", "6"}, 5, true, NULL},
	    {{"node", "-z", "left", "", "6"}, 5, false, "-z"},
	    {{"node", "-z", "top", "5", "inf"}, 5, false, "-z"},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct ipc_command cmd;
		char err[256] = "";
		bool ok = ipc_parse(cases[i].argc, (char **)cases[i].argv, &cmd, err, sizeof(err));
		CHECK(ok == cases[i].ok);
		if (!ok && cases[i].flag != NULL && strstr(err, cases[i].flag) == NULL) {
			fprintf(stderr, "FAIL case %zu: error '%s' does not name %s\n", i, err,
				cases[i].flag);
			failures++;
		}
	}
}

/*
 * shale-bf9.9.1: an argument that does not fit its field, or a list longer than its array, is
 * refused; nothing runs truncated. "@" in a word becomes `limit` bytes of "a" (fill NULL), or a
 * lone
 * "@" becomes `limit` copies of fill. At the limit the parse succeeds; one over it fails.
 */
static void test_input_limits(void) {
	static const struct {
		const char *argv[7];
		int argc;
		int limit;
		const char *fill;
	} cases[] = {
	    {{"node", "@", "-f"}, 3, 127, NULL},
	    {{"desktop", "-n", "@"}, 3, 63, NULL},
	    {{"monitor", "-n", "@"}, 3, 63, NULL},
	    {{"monitor", "--mode", "@"}, 3, 63, NULL},
	    {{"monitor", "-d", "@"}, 3, 63, NULL},
	    {{"monitor", "-d", "@"}, 3, IPC_MAX_NAMES, "d"},
	    {{"monitor", "-a", "@"}, 3, IPC_MAX_NAMES, "d"},
	    {{"monitor", "-o", "@"}, 3, IPC_MAX_NAMES, "d"},
	    {{"group", "-r", "@", "id"}, 4, 63, NULL},
	    {{"group", "-r", "r", "@"}, 4, 127, NULL},
	    {{"group", "--policy", "@", "park"}, 4, 63, NULL},
	    {{"group", "--fallback", "@", "r"}, 4, 63, NULL},
	    {{"group", "--fallback", "r", "@"}, 4, 63, NULL},
	    {{"group", "--policy", "r", "park", "--fallback", "r", "@"}, 7, 63, NULL},
	    {{"group", "-g", "@", "r:d"}, 4, 63, NULL},
	    {{"group", "-g", "g", "@"}, 4, IPC_MAX_NAMES, "r:d"},
	    {{"group", "-g", "g", "@:d"}, 4, 63, NULL},
	    {{"group", "-g", "g", "r:@"}, 4, 63, NULL},
	    {{"rule", "-a", "p", "@", "x"}, 5, 509, NULL},
	    {{"group", "-a", "@"}, 3, 63, NULL},
	    {{"group", "-m", "@", "focused"}, 4, 63, NULL},
	    {{"rule", "-a", "@"}, 3, 255, NULL},
	    {{"rule", "-a", "p", "@"}, 4, 511, NULL},
	    {{"rule", "-r", "@"}, 3, 15, NULL},
	    {{"config", "-r", "@", "k"}, 4, 63, NULL},
	    {{"config", "@"}, 2, 127, NULL},
	    {{"config", "k", "@"}, 3, 255, NULL},
	    {{"wm", "--unbind", "@"}, 3, 255, NULL},
	    {{"wm", "--bind", "@", "--", "x"}, 5, 255, NULL},
	    {{"wm", "--bind", "c", "--", "@"}, 5, 255, NULL},
	    {{"wm", "--bind", "c", "--", "@"}, 5, SHALE_MAX_BIND_ARGS, "x"},
	    {{"overview", "--mode", "@"}, 3, 15, NULL},
	    {{"overview", "--filter", "@"}, 3, 31, NULL},
	    {{"overview", "--layout", "@"}, 3, 15, NULL},
	    {{"overview", "--action", "@"}, 3, 511, NULL},
	    {{"scratchpad", "toggle", "@"}, 3, 63, NULL},
	};
	static char word[1024];
	static char token[1100];
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		for (int over = 0; over <= 1; over++) {
			int n = cases[i].limit + over;
			char *argv[64];
			int argc = 0;
			for (int j = 0; j < cases[i].argc; j++) {
				const char *at = strchr(cases[i].argv[j], '@');
				if (at == NULL) {
					argv[argc++] = (char *)cases[i].argv[j];
				} else if (cases[i].fill == NULL) {
					memset(word, 'a', (size_t)n);
					word[n] = '\0';
					snprintf(token, sizeof(token), "%.*s%s%s",
						 (int)(at - cases[i].argv[j]), cases[i].argv[j],
						 word, at + 1);
					argv[argc++] = token;
				} else {
					for (int k = 0; k < n; k++) {
						argv[argc++] = (char *)cases[i].fill;
					}
				}
			}
			struct ipc_command cmd;
			char err[256] = "";
			bool ok = ipc_parse(argc, argv, &cmd, err, sizeof(err));
			if (ok != !over) {
				fprintf(stderr, "FAIL limit case %zu (%s %s, %d): ok=%d err='%s'\n",
					i, cases[i].argv[0], cases[i].argv[1], n, ok, err);
				failures++;
			}
		}
	}
}

/* A selector with more parts than the parser holds is refused, not cut (a dropped ~floating
 * filter would make node -c close a floating window). */
static void test_selector_parts_limit(void) {
	char sel[256] = "focused";
	for (int parts = 2; parts <= 12; parts++) {
		size_t len = strlen(sel);
		snprintf(sel + len, sizeof(sel) - len, ".local");
		char *argv[] = {"node", sel, "-f"};
		struct ipc_command cmd;
		char err[256] = "";
		bool ok = ipc_parse(3, argv, &cmd, err, sizeof(err));
		if (ok != (parts <= 11)) {
			fprintf(stderr, "FAIL selector with %d parts: ok=%d err='%s'\n", parts, ok,
				err);
			failures++;
		}
	}
}

int main(void) {
	test_input_limits();
	test_selector_parts_limit();
	test_node_number_arguments();
	test_focus_uses_command_target();
	test_node_focus();
	test_node_selector_filters();
	test_node_negated_filter();
	test_node_negated_filter_bang();
	test_node_flag_with_value();
	test_node_flag_default_toggle();
	test_node_move_resize();
	test_node_multi_action();
	test_node_presel_dir_and_insert_receptacle_flags();
	test_node_split_even();
	test_desktop_layout();
	test_workspace_alias();
	test_desktop_monitor_qualified_swap();
	test_desktop_layout_cycle();
	test_desktop_add_void();
	test_desktop_invalid_layout();
	test_monitor_pos_and_mode();
	test_monitor_transform_and_enabled();
	test_monitor_add_desktops();
	test_monitor_bspwm_desktop_ring();
	test_group_define_role();
	test_group_policy_with_fallback();
	test_group_fallback_alone();
	test_group_policy_invalid_value();
	test_group_define_group();
	test_group_define_group_bad_member();
	test_group_activate();
	test_group_reclaim();
	test_group_unknown_flag();
	test_query_requires_flag();
	test_query_tree_with_scope();
	test_query_windows();
	test_rule_add();
	test_rule_remove_all();
	test_config_get_set();
	test_config_scoped();
	test_wm_verbs();
	test_scratchpad_toggle_last();
	test_scratchpad_toggle_profile();
	test_scratchpad_promote();
	test_scratchpad_demote_move();
	test_node_move_dir_and_drop();
	test_easymotion_default_and_action_template();
	test_easymotion_rejects_long_action();
	test_overview_verbs();
	test_subscribe_json_and_types();
	test_malformed_inputs();

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_parser: all tests passed\n");
	return 0;
}
