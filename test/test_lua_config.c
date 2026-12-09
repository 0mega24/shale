// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "shale.h"

static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)
#define REQUIRE(cond)                                                                              \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
			return;                                                                    \
		}                                                                                  \
	} while (0)

static char tmpdir[256];

static void make_tmpdir(void) {
	snprintf(tmpdir, sizeof(tmpdir), "/tmp/shale-lua-config-test-XXXXXX");
	if (mkdtemp(tmpdir) == NULL) {
		fprintf(stderr, "mkdtemp failed\n");
		exit(1);
	}
	char shale_dir[512];
	snprintf(shale_dir, sizeof(shale_dir), "%s/shale", tmpdir);
	if (mkdir(shale_dir, 0755) != 0) {
		fprintf(stderr, "mkdir failed\n");
		exit(1);
	}
	setenv("XDG_CONFIG_HOME", tmpdir, 1);
}

static void write_init_lua(const char *contents) {
	char path[512];
	snprintf(path, sizeof(path), "%s/shale/init.lua", tmpdir);
	FILE *f = fopen(path, "w");
	if (f == NULL) {
		fprintf(stderr, "failed to write %s\n", path);
		exit(1);
	}
	fputs(contents, f);
	fclose(f);
}

/* The example in the configuration reference is the fixture, so the docs cannot drift from
 * what loads. */
static void write_docs_example(void) {
	const char *doc_path = getenv("SHALE_CONFIG_DOC");
	if (doc_path == NULL) {
		fprintf(stderr, "SHALE_CONFIG_DOC is not set\n");
		exit(1);
	}
	FILE *doc = fopen(doc_path, "r");
	if (doc == NULL) {
		fprintf(stderr, "cannot read %s\n", doc_path);
		exit(1);
	}
	static char text[65536];
	size_t len = fread(text, 1, sizeof(text) - 1, doc);
	fclose(doc);
	text[len] = '\0';
	const char *marker = strstr(text, "Example covering every Lua API:");
	const char *start = marker != NULL ? strstr(marker, "```lua\n") : NULL;
	char *end = start != NULL ? strstr(start + 7, "```") : NULL;
	if (end == NULL) {
		fprintf(stderr, "no Lua example in %s\n", doc_path);
		exit(1);
	}
	*end = '\0';
	write_init_lua(start + 7);
	char path[512];
	snprintf(path, sizeof(path), "%s/shale/common.lua", tmpdir);
	FILE *f = fopen(path, "w");
	if (f == NULL) {
		fprintf(stderr, "failed to write %s\n", path);
		exit(1);
	}
	fputs("return {terminal = \"foot\"}\n", f);
	fclose(f);
}

static void remove_init_lua(void) {
	char path[512];
	snprintf(path, sizeof(path), "%s/shale/init.lua", tmpdir);
	unlink(path);
}

static void setup_server(struct shale_server *server) {
	memset(server, 0, sizeof(*server));
	wl_list_init(&server->children);
	wl_list_init(&server->capture_toplevels);
	wl_list_init(&server->outputs);
	wl_list_init(&server->floating.entries);
	wl_list_init(&server->ipc.connections);
	server->wl_display = wl_display_create();
	shale_config_init(server);
	shale_anim_profile_store_init(server);
	shale_monitor_profile_store_init(server);
	shale_workspace_group_store_init(server);
	wl_list_init(&server->autostart_commands);
	shale_rule_init(server);
	shale_bindings_init(server);
	shale_scratchpad_init(server);
	shale_idle_init(server);
}

static void teardown_server(struct shale_server *server) {
	/* autostart() spawns real children; reap them so their watch records are freed. */
	while (waitpid(-1, NULL, 0) > 0) {
	}
	shale_child_reap(server);
	/* Autostart entries are private to config_lua.c; each starts with its list link. */
	while (!wl_list_empty(&server->autostart_commands)) {
		struct wl_list *link = server->autostart_commands.next;
		/* The list unlink in the loop body is invisible to the analyzer. */
		/* NOLINTNEXTLINE(clang-analyzer-unix.Malloc) */
		wl_list_remove(link);
		free(link);
	}
	shale_child_reap(server);
	shale_bindings_finish(server);
	shale_idle_finish(server);
	shale_rule_remove_all(server);
	shale_workspace_group_store_clear(server);
	shale_monitor_profile_store_clear(server);
	shale_anim_profile_store_finish(server);
	shale_config_finish(server);
	wl_display_destroy(server->wl_display);
}

static int rule_count(struct shale_server *server) {
	int n = 0;
	struct shale_rule *r;
	wl_list_for_each(r, &server->rules.rules, link) {
		n++;
	}
	return n;
}

static void count_role_cb(struct shale_monitor_role *role, void *data) {
	(void)role;
	int *n = data;
	(*n)++;
}

static int role_count(struct shale_server *server) {
	int n = 0;
	shale_monitor_role_for_each(server, count_role_cb, &n);
	return n;
}

static void count_group_cb(struct shale_workspace_group *group, void *data) {
	(void)group;
	int *n = data;
	(*n)++;
}

static int group_count(struct shale_server *server) {
	int n = 0;
	shale_workspace_group_for_each(server, count_group_cb, &n);
	return n;
}

static void count_member_cb(struct shale_group_member_ref member, void *data) {
	(void)member;
	int *n = data;
	(*n)++;
}

static int group_member_count(struct shale_workspace_group *group) {
	int n = 0;
	shale_workspace_group_member_for_each(group, count_member_cb, &n);
	return n;
}

static void test_bind_rule_config_staged_and_applied(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("bind(\"super+Return\", \"true\")\n"
		       "rule(\"Alacritty\", {state=\"floating\", opacity=\"0.9\"})\n"
		       "config(\"border_width\", \"9\")\n"
		       "config{window_gap = 12, split_ratio = 0.4}\n");

	CHECK(shale_lua_reload(&server));

	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+Return") != NULL);
	free(list);

	CHECK(rule_count(&server) == 1);
	struct shale_rule *r = wl_container_of(server.rules.rules.next, r, link);
	CHECK(strcmp(r->pattern, "Alacritty") == 0);
	CHECK(strstr(r->options, "state=floating") != NULL);
	CHECK(strstr(r->options, "opacity=0.9") != NULL);
	CHECK(r->from_lua);

	CHECK(strcmp(shale_config_get(&server, "border_width"), "9") == 0);
	CHECK(strcmp(shale_config_get(&server, "window_gap"), "12") == 0);
	CHECK(strcmp(shale_config_get(&server, "split_ratio"), "0.4") == 0);

	teardown_server(&server);
}

static void test_reload_clears_removed_binds_preserves_shalec(void) {
	struct shale_server server;
	setup_server(&server);

	char err[256];
	char *argv[4] = {"true", NULL, NULL, NULL};
	CHECK(shale_bindings_add(&server, "super+z", argv, 1, err, sizeof(err)));

	write_init_lua("bind(\"super+a\", \"true\")\nbind(\"super+b\", \"true\")\n");
	CHECK(shale_lua_reload(&server));

	char *list = shale_bindings_list(&server);
	REQUIRE(list != NULL);
	CHECK(strstr(list, "super+z") != NULL);
	CHECK(strstr(list, "super+a") != NULL);
	CHECK(strstr(list, "super+b") != NULL);
	free(list);

	write_init_lua("bind(\"super+a\", \"true\")\n");
	CHECK(shale_lua_reload(&server));

	list = shale_bindings_list(&server);
	REQUIRE(list != NULL);
	CHECK(strstr(list, "super+z") != NULL); /* shalec-owned bind survives */
	CHECK(strstr(list, "super+a") != NULL);
	CHECK(strstr(list, "super+b") == NULL); /* dropped from init.lua, so cleared */
	free(list);

	teardown_server(&server);
}

/* shale-43k.2: a reload replaces only Lua-owned entries; a dropped Lua key returns to its default.
 */
static void test_reload_restores_defaults_keeps_ipc_entries(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("config(\"border_width\", \"7\")\n"
		       "role(\"laptop\", {identity=\"AUO:B140HAN:0\"})\n");
	REQUIRE(shale_lua_reload(&server));
	CHECK(strcmp(shale_config_get(&server, "border_width"), "7") == 0);
	CHECK(role_count(&server) == 1);
	CHECK(shale_config_set(&server, "window_gap", "5"));
	CHECK(shale_rule_add(&server, "IpcOnly", "state=floating") != 0);

	write_init_lua("-- empty\n");
	REQUIRE(shale_lua_reload(&server));
	const char *border = shale_config_get(&server, "border_width");
	CHECK(border != NULL && strcmp(border, "2") == 0);
	CHECK(role_count(&server) == 0);
	CHECK(strcmp(shale_config_get(&server, "window_gap"), "5") == 0);
	CHECK(rule_count(&server) == 1);

	teardown_server(&server);
}

static void test_syntax_error_rejects_atomically(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("bind(\"super+a\", \"true\")\n");
	CHECK(shale_lua_reload(&server));
	char *before = shale_bindings_list(&server);
	REQUIRE(before != NULL);

	write_init_lua("bind(\"super+a\" -- unbalanced paren, syntax error\n");
	CHECK(!shale_lua_reload(&server));

	char *after = shale_bindings_list(&server);
	REQUIRE(after != NULL);
	CHECK(strcmp(before, after) == 0);

	free(before);
	free(after);
	teardown_server(&server);
}

static void test_runtime_error_rejects_atomically(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("bind(\"super+a\", \"true\")\nconfig(\"border_width\", \"3\")\n");
	CHECK(shale_lua_reload(&server));
	const char *before = shale_config_get(&server, "border_width");
	CHECK(strcmp(before, "3") == 0);

	write_init_lua("config(\"border_width\", \"77\")\n"
		       "bind(\"super+c\", \"true\")\n"
		       "error(\"boom\")\n");
	CHECK(!shale_lua_reload(&server));

	CHECK(strcmp(shale_config_get(&server, "border_width"), "3") == 0);
	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+c") == NULL);
	free(list);

	teardown_server(&server);
}

/* A script that never ends must fail within the 2 s evaluation deadline and keep the old config. */
static void test_nonterminating_script_rejects_atomically(void) {
	static const char *const hangs[] = {
	    "while true do end\n",
	    "while true do pcall(function() while true do end end) end\n",
	    "local function f() return 1 + f() end\nf()\n",
	};
	for (size_t i = 0; i < sizeof(hangs) / sizeof(hangs[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		write_init_lua("config(\"border_width\", \"3\")\n");
		CHECK(shale_lua_reload(&server));

		char script[256];
		snprintf(script, sizeof(script), "config(\"border_width\", \"77\")\n%s", hangs[i]);
		write_init_lua(script);
		struct timespec start, end;
		clock_gettime(CLOCK_MONOTONIC, &start);
		CHECK(!shale_lua_reload(&server));
		clock_gettime(CLOCK_MONOTONIC, &end);
		double secs = (double)(end.tv_sec - start.tv_sec) +
			      (double)(end.tv_nsec - start.tv_nsec) / 1e9;
		CHECK(secs < 2.5);
		CHECK(strcmp(shale_config_get(&server, "border_width"), "3") == 0);
		teardown_server(&server);
	}
}

static void test_config_for_unknown_scope_rejects_whole_reload(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("bind(\"super+d\", \"true\")\n"
		       "config_for(\"no-such-monitor\", \"border_width\", \"5\")\n");
	CHECK(!shale_lua_reload(&server));

	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+d") == NULL);
	free(list);

	teardown_server(&server);
}

static void test_missing_init_lua_is_not_an_error(void) {
	struct shale_server server;
	setup_server(&server);
	remove_init_lua();

	CHECK(shale_lua_reload(&server));

	teardown_server(&server);
}

static void test_startup_default_registers_binds(void) {
	struct shale_server server;
	setup_server(&server);
	remove_init_lua();

	shale_lua_init(&server);

	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+Return") != NULL);
	free(list);

	teardown_server(&server);
}

static void test_role_group_staged_and_applied(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("role(\"laptop\", {identity=\"DEL:U2720Q:ABC123\", "
		       "policy=\"collapse\", fallback=\"remote\"})\n"
		       "role(\"remote\", {identity=\"AUO:B140HAN:0\"})\n"
		       "group(\"1\", {laptop=\"1\", remote=\"1\"})\n");

	CHECK(shale_lua_reload(&server));
	CHECK(role_count(&server) == 2);
	CHECK(group_count(&server) == 1);

	struct shale_monitor_role *r = shale_monitor_role_find_by_name(&server, "laptop");
	CHECK(r != NULL);
	CHECK(shale_monitor_role_get_policy(r) == ROLE_POLICY_COLLAPSE);
	CHECK(strcmp(shale_monitor_role_get_identity(r), "DEL:U2720Q:ABC123") == 0);
	CHECK(strcmp(shale_monitor_role_get_fallback_role(r), "remote") == 0);

	struct shale_monitor_role *r2 = shale_monitor_role_find_by_name(&server, "remote");
	CHECK(r2 != NULL);
	CHECK(shale_monitor_role_get_policy(r2) == ROLE_POLICY_PARK);

	struct shale_workspace_group *g = shale_workspace_group_find(&server, "1");
	CHECK(g != NULL);
	CHECK(group_member_count(g) == 2);

	teardown_server(&server);
}

static void test_role_syntax_error_rejects_atomically(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("role(\"laptop\", {identity=\"DEL:U2720Q:ABC123\"})\n");
	CHECK(shale_lua_reload(&server));
	CHECK(role_count(&server) == 1);

	write_init_lua("role(\"laptop\", {identity=\"X\" -- unbalanced paren\n");
	CHECK(!shale_lua_reload(&server));

	CHECK(role_count(&server) == 1);
	struct shale_monitor_role *r = shale_monitor_role_find_by_name(&server, "laptop");
	CHECK(r != NULL);
	CHECK(strcmp(shale_monitor_role_get_identity(r), "DEL:U2720Q:ABC123") == 0);

	teardown_server(&server);
}

static void test_role_invalid_policy_rejects_whole_reload(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("bind(\"super+d\", \"true\")\n"
		       "role(\"laptop\", {identity=\"X:Y:Z\", policy=\"bogus\"})\n");
	CHECK(!shale_lua_reload(&server));

	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+d") == NULL);
	free(list);

	CHECK(role_count(&server) == 0);

	teardown_server(&server);
}

static void test_group_over_member_limit_rejects_whole_reload(void) {
	struct shale_server server;
	setup_server(&server);
	char log_path[512];
	snprintf(log_path, sizeof(log_path), "%s/group-limit.log", tmpdir);
	shale_log_set_file(log_path);

	write_init_lua("local m = {}\n"
		       "for i = 1, 32 do m[\"r\" .. i] = \"1\" end\n"
		       "group(\"full\", m)\n");
	CHECK(shale_lua_reload(&server));
	struct shale_workspace_group *g = shale_workspace_group_find(&server, "full");
	CHECK(g != NULL && group_member_count(g) == 32);

	write_init_lua("local m = {}\n"
		       "for i = 1, 33 do m[\"r\" .. i] = \"1\" end\n"
		       "group(\"big\", m)\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(shale_workspace_group_find(&server, "big") == NULL);
	g = shale_workspace_group_find(&server, "full");
	CHECK(g != NULL && group_member_count(g) == 32);

	shale_log_set_file(NULL);
	char text[4096] = {0};
	FILE *f = fopen(log_path, "r");
	REQUIRE(f != NULL);
	fread(text, 1, sizeof(text) - 1, f);
	fclose(f);
	unlink(log_path);
	CHECK(strstr(text, "init.lua:3: group('big', ...): more than 32 members") != NULL);

	teardown_server(&server);
}

static void test_monitor_output_fields_validate_atomically(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("bind(\"super+m\", \"true\")\n"
		       "monitor(\"DEL:U2720Q:ABC123\", {scale=2, "
		       "transform=\"flipped-90\", enabled=false})\n");
	CHECK(shale_lua_reload(&server));

	write_init_lua("bind(\"super+n\", \"true\")\n"
		       "monitor(\"DEL:U2720Q:ABC123\", {scale=9})\n");
	CHECK(!shale_lua_reload(&server));
	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+m") != NULL);
	CHECK(list != NULL && strstr(list, "super+n") == NULL);
	free(list);

	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {scale=1.25})\n");
	CHECK(shale_lua_reload(&server));
	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {scale=0.25})\n");
	CHECK(!shale_lua_reload(&server));
	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {transform=\"45\"})\n");
	CHECK(!shale_lua_reload(&server));
	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {enabled=\"false\"})\n");
	CHECK(!shale_lua_reload(&server));

	teardown_server(&server);
}

/* Every output field of monitor() reaches the stored profile with its value. */
static void test_monitor_output_fields_stored(void) {
	struct shale_server server;
	setup_server(&server);
	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {pos={10, 20}, mode=\"1920x1080@59.94\", "
		       "scale=1.5, transform=\"flipped-90\", enabled=false})\n");
	CHECK(shale_lua_reload(&server));

	struct wlr_output wlr_output = {
	    .name = "DP-1", .make = "DEL", .model = "U2720Q", .serial = "ABC123"};
	struct shale_output output = {.server = &server, .wlr_output = &wlr_output};
	struct shale_output_config c;
	CHECK(shale_monitor_profile_output_config(&server, &output, &c));
	CHECK(c.has_position && c.x == 10 && c.y == 20);
	CHECK(c.has_mode && c.width == 1920 && c.height == 1080 && c.refresh_mhz == 59940);
	CHECK(c.has_scale && c.scale == 1.5);
	CHECK(c.has_transform && c.transform == WL_OUTPUT_TRANSFORM_FLIPPED_90);
	CHECK(c.has_enabled && !c.enabled);
	teardown_server(&server);
}

/* config_for names the monitor by the name the same file gives it in monitor(). */
static void test_docs_example_loads_with_monitor_absent(void) {
	struct shale_server server;
	setup_server(&server);
	write_docs_example();

	CHECK(shale_lua_reload(&server));
	CHECK(strcmp(shale_config_get(&server, "window_gap"), "8") == 0);
	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+Return") != NULL);
	free(list);

	/* The monitor connects later: the stored profile names it and applies its scope. */
	struct wlr_output wlr_output = {
	    .name = "DP-1", .make = "DEL", .model = "U2720Q", .serial = "ABC123", .enabled = true};
	struct shale_monitor monitor = {.id = 1};
	struct shale_output output = {
	    .server = &server, .wlr_output = &wlr_output, .monitor = &monitor};
	monitor.output = &output;
	server.mon_head = &monitor;
	shale_monitor_profile_apply_logical(&server, &output);
	CHECK(strcmp(monitor.name, "desk") == 0);
	const char *gap = shale_config_get_for_monitor(&server, &monitor, "window_gap");
	CHECK(gap != NULL && strcmp(gap, "12") == 0);

	for (struct shale_desktop *d = monitor.desk_head, *next; d != NULL; d = next) {
		next = d->next;
		free(d);
	}
	server.mon_head = NULL;
	teardown_server(&server);
}

static void test_docs_example_loads_with_monitor_present(void) {
	struct shale_server server;
	setup_server(&server);
	struct shale_monitor monitor = {.id = 1};
	snprintf(monitor.name, sizeof(monitor.name), "DP-1");
	snprintf(monitor.make, sizeof(monitor.make), "DEL");
	snprintf(monitor.model, sizeof(monitor.model), "U2720Q");
	snprintf(monitor.serial, sizeof(monitor.serial), "ABC123");
	server.mon_head = &monitor;
	write_docs_example();

	/* Startup, not reload: a rejected user file would fall back to the built-in defaults. */
	shale_lua_init(&server);
	CHECK(server.config_error[0] == '\0');
	const char *gap = shale_config_get_for_monitor(&server, &monitor, "window_gap");
	CHECK(gap != NULL && strcmp(gap, "12") == 0);
	CHECK(strcmp(shale_config_get(&server, "window_gap"), "8") == 0);
	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+Return") != NULL);
	free(list);

	server.mon_head = NULL;
	teardown_server(&server);
}

static void test_startup_falls_back_to_default_after_failed_apply(void) {
	struct shale_server server;
	setup_server(&server);
	write_init_lua("bind(\"super+x\", \"true\")\n"
		       "config_for(\"no-such-monitor\", \"window_gap\", 1)\n");

	shale_lua_init(&server);

	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+Return") != NULL);
	CHECK(list != NULL && strstr(list, "super+x") == NULL);
	free(list);

	teardown_server(&server);
}

/* Every write goes through the typed schema in src/config.c: a bad key or value rejects the
 * whole reload and changes nothing. */
static void test_config_schema_rejects_bad_values(void) {
	static const char *const bad[] = {
	    "config(\"no_such.key\", 5)",		 /* unknown key */
	    "config(\"border_width\", \"banana\")",	 /* not a number */
	    "config(\"border_width\", \"5px\")",	 /* trailing text */
	    "config(\"border_width\", \"99999999999\")", /* int overflow */
	    "config(\"border_width\", 1e20)",		 /* Lua writes 1e+20 */
	    "config(\"split_ratio\", 0/0)",		 /* NaN */
	    "config(\"split_ratio\", 1/0)",		 /* inf */
	    "config(\"split_ratio\", \"0.5x\")",
	    "config(\"blur.enabled\", \"maybe\")",
	    "config(\"focused_border_color\", \"#12345\")",
	    "config(\"focused_border_color\", \"#12345G\")",
	    "config(\"focused_border_color\", \"red\")",
	    "config(\"bsp.overflow_policy\", \"tile\")", /* float-only policy (F-14) */
	    "config{border_width = \"wide\"}",
	    "config_for(\"DEL:U2720Q:ABC123\", \"no_such.key\", 5)",
	    "config_for(\"DEL:U2720Q:ABC123\", \"border_width\", \"wide\")",
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		write_init_lua("config(\"border_width\", 3)\n");
		REQUIRE(shale_lua_reload(&server));

		char text[256];
		snprintf(text, sizeof(text), "bind(\"super+q\", \"true\")\n%s\n", bad[i]);
		write_init_lua(text);
		if (shale_lua_reload(&server)) {
			fprintf(stderr, "FAIL accepted: %s\n", bad[i]);
			failures++;
		}
		const char *width = shale_config_get(&server, "border_width");
		CHECK(width != NULL && strcmp(width, "3") == 0);
		CHECK(shale_config_get(&server, "no_such.key") == NULL);
		teardown_server(&server);
	}

	struct shale_server server;
	setup_server(&server);
	write_init_lua("config{border_width = 4, split_ratio = 0.25, [\"blur.enabled\"] = true}\n"
		       "config(\"focused_border_color\", \"#11223344\")\n"
		       "config(\"normal_border_color\", \"#aabbcc\")\n"
		       "config(\"keyboard.layout\", \"\")\n"
		       "config(\"animation.layer.dunst\", \"slide-right\")\n"
		       "config(\"bsp.overflow_policy\", \"float\")\n"
		       "config(\"mirror.DEL:U2720Q:ABC123\", \"primary\")\n"
		       "config(\"input.accel_speed\", -0)\n"
		       "config_for(\"DEL:U2720Q:ABC123\", \"border_width\", 6)\n");
	CHECK(shale_lua_reload(&server));
	CHECK(strcmp(shale_config_get(&server, "border_width"), "4") == 0);
	CHECK(strcmp(shale_config_get(&server, "animation.layer.dunst"), "slide-right") == 0);
	const char *mirror = shale_config_get(&server, "mirror.DEL:U2720Q:ABC123");
	CHECK(mirror != NULL && strcmp(mirror, "primary") == 0);
	teardown_server(&server);
}

/* One row per fixed buffer on the Lua path. The snippet sees `s`, a string of n fill bytes, and
 * n itself. n = max loads; n = max + 1 fails with the line named and the old config kept. */
static void test_over_limit_values_rejected(void) {
	static const struct {
		const char *snippet;
		char fill;
		size_t max;
	} rows[] = {
	    {"bind(\"super+q\", s)", 'a', 255},
	    {"rule(s, {state=\"floating\"})", 'a', 255},
	    {"rule(\"x\", {title=s})", 'a', 505}, /* "title=" + s fills options[512] */
	    {"config(\"easymotion.keys\", s)", 'a', 255},
	    {"config{[\"easymotion.keys\"] = s}", 'a', 255},
	    {"config(\"animation.layer.\" .. s, \"x\")", 'a', 111},
	    {"config_for(\"A:B:\" .. s, \"border_width\", 1)", 'a', 123},
	    {"config_for(\"A:B:C\", \"animation.layer.\" .. s, \"x\")", 'a', 42},
	    {"profile(s, {})", 'a', 63},
	    {"profile(\"p\", {open={curve=s}})", 'a', 127},
	    {"monitor(\"A:B:\" .. s, {scale=1})", 'a', 123},
	    {"monitor(\"A:B:C\", {mode=\"1920x1080@60.\" .. s})", '0', 50},
	    {"monitor(\"A:B:C\", {desktop={s}})", 'a', 63},
	    {"monitor(\"A:B:C\", {name=s})", 'a', 127},
	    {"role(s, {identity=\"A:B:C\"})", 'a', 63},
	    {"role(\"r\", {identity=\"A:B:\" .. s})", 'a', 123},
	    {"role(\"r\", {identity=\"A:B:C\", fallback=s})", 'a', 63},
	    {"group(s, {r=\"1\"})", 'a', 63},
	    {"group(\"g\", {[s]=\"1\"})", 'a', 63},
	    {"group(\"g\", {r=s})", 'a', 63},
	    {"autostart(s)", 'a', 511},
	    {"idle({{timeout_ms=1, action=s}})", 'a', 255},
	    {"local t = {} for i = 1, n do t[i] = \"d\" end monitor(\"A:B:C\", {desktop=t})", 'a',
	     32},
	    {"local t = {} for i = 1, n do t[i] = {timeout_ms=i, action=\"x\"} end idle(t)", 'a',
	     16},
	};
	char log_path[512];
	snprintf(log_path, sizeof(log_path), "%s/limit.log", tmpdir);
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		for (size_t n = rows[i].max; n <= rows[i].max + 1; n++) {
			struct shale_server server;
			setup_server(&server);
			write_init_lua("config(\"border_width\", 3)\n");
			REQUIRE(shale_lua_reload(&server));
			unlink(log_path);
			shale_log_set_file(log_path);

			char text[512];
			snprintf(text, sizeof(text),
				 "config(\"border_width\", 5) local n = %zu local s = "
				 "string.rep(\"%c\", n)\n%s\n",
				 n, rows[i].fill, rows[i].snippet);
			write_init_lua(text);
			bool fits = n == rows[i].max;
			if (shale_lua_reload(&server) != fits) {
				fprintf(stderr, "FAIL n=%zu %s: %s\n", n,
					fits ? "refused" : "accepted", rows[i].snippet);
				failures++;
			}
			shale_log_set_file(NULL);
			const char *width = shale_config_get(&server, "border_width");
			CHECK(width != NULL && strcmp(width, fits ? "5" : "3") == 0);
			char log[4096] = {0};
			FILE *f = fopen(log_path, "r");
			if (f != NULL) {
				fread(log, 1, sizeof(log) - 1, f);
				fclose(f);
			}
			if (!fits && strstr(log, "init.lua:2: ") == NULL) {
				fprintf(stderr, "FAIL no line in error: %s\n", rows[i].snippet);
				failures++;
			}
			teardown_server(&server);
		}
	}
	unlink(log_path);

	/* The IPC path writes through shale_config_set: a key of 128 bytes is refused, not cut. */
	struct shale_server server;
	setup_server(&server);
	char key[160];
	snprintf(key, sizeof(key), "animation.layer.%0112d", 0);
	CHECK(!shale_config_set(&server, key, "x"));
	key[127] = '\0';
	CHECK(shale_config_set(&server, key, "x"));
	teardown_server(&server);
}

/* A pcall that catches an over-limit error stages nothing: no cut or empty object is applied,
 * and the rest of init.lua still loads. */
static void test_pcall_over_limit_stages_nothing(void) {
	static const char *rows[] = {
	    "pcall(rule, \"x\", {a=s})",
	    "pcall(rule, s, {state=\"floating\"})",
	    "pcall(group, \"g\", {r=s})",
	    "pcall(group, s, {r=\"1\"})",
	    "pcall(bind, s:sub(1, 300), \"foot\")",
	    "pcall(bind, \"super+y\", s)",
	    "pcall(role, s, {identity=\"A:B:C\"})",
	    "pcall(config, \"easymotion.keys\", s)",
	    "pcall(autostart, s)",
	    "pcall(idle, {{timeout_ms=5, action=s}})",
	};
	static const char *base = "config(\"border_width\", 5) bind(\"super+z\", \"true\") "
				  "idle({{timeout_ms=1000, action=\"x\"}}) local s = "
				  "string.rep(\"a\", 600)\n";
	struct shale_server server;
	setup_server(&server);
	write_init_lua(base);
	REQUIRE(shale_lua_reload(&server));
	char *want = shale_bindings_list(&server);
	REQUIRE(want != NULL);
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		char text[1024];
		snprintf(text, sizeof(text), "%s%s\n", base, rows[i]);
		write_init_lua(text);
		if (!shale_lua_reload(&server)) {
			fprintf(stderr, "FAIL reload refused: %s\n", rows[i]);
			failures++;
		}
		char *binds = shale_bindings_list(&server);
		const char *keys = shale_config_get(&server, "easymotion.keys");
		if (rule_count(&server) != 0 || group_count(&server) != 0 ||
		    role_count(&server) != 0 || binds == NULL || strcmp(binds, want) != 0 ||
		    !wl_list_empty(&server.autostart_commands) || server.idle.entry_count != 1 ||
		    server.idle.entries[0].timeout_ms != 1000 ||
		    strcmp(shale_config_get(&server, "border_width"), "5") != 0 || keys == NULL ||
		    strcmp(keys, "abcdefghijklmnopqrstuvwxyz") != 0) {
			fprintf(stderr, "FAIL staged after pcall: %s\n", rows[i]);
			failures++;
		}
		free(binds);
	}
	free(want);
	teardown_server(&server);
}

/* One snapshot of every Lua-owned store that IPC can show. */
struct store_snapshot {
	char *binds;
	int rules, roles, groups, idle, monitor_profiles;
	char border_width[32];
	char fallback[64];
};

static struct store_snapshot take_snapshot(struct shale_server *server) {
	struct store_snapshot s = {.binds = shale_bindings_list(server),
				   .rules = rule_count(server),
				   .roles = role_count(server),
				   .groups = group_count(server),
				   .idle = server->idle.entry_count,
				   .monitor_profiles = wl_list_length(&server->monitor_profiles)};
	snprintf(s.border_width, sizeof(s.border_width), "%s",
		 shale_config_get(server, "border_width"));
	struct shale_monitor_role *r = shale_monitor_role_find_by_name(server, "side");
	snprintf(s.fallback, sizeof(s.fallback), "%s",
		 r != NULL ? shale_monitor_role_get_fallback_role(r) : "");
	return s;
}

static bool snapshot_equal(const struct store_snapshot *a, const struct store_snapshot *b) {
	return a->binds != NULL && b->binds != NULL && strcmp(a->binds, b->binds) == 0 &&
	       a->rules == b->rules && a->roles == b->roles && a->groups == b->groups &&
	       a->idle == b->idle && a->monitor_profiles == b->monitor_profiles &&
	       strcmp(a->border_width, b->border_width) == 0 &&
	       strcmp(a->fallback, b->fallback) == 0;
}

/* The candidate is checked as a whole before any store changes: a late error keeps every old
 * store and reports the error; a reference to a role declared later in the same file loads. */
static void test_whole_candidate_validated_before_swap(void) {
	static const char *base = "config(\"border_width\", 3)\n"
				  "bind(\"super+a\", \"true\")\nbind(\"super+b;c\", \"true\")\n"
				  "rule(\"foot\", {state=\"floating\"})\n"
				  "role(\"base\", {identity=\"A:B:C\"})\n"
				  "role(\"side\", {identity=\"D:E:F\", fallback=\"base\"})\n"
				  "group(\"g\", {base=\"1\"})\n"
				  "monitor(\"A:B:C\", {name=\"left\"})\n"
				  "idle({{timeout_ms=1000, action=\"dim\"}})\n";
	static const struct {
		const char *tail;
		bool loads;
	} rows[] = {
	    {"bind(\"super+c\", \"true\")\nbind(\"super+d;super+NotAKey\", \"true\")", false},
	    {"bind(\"super+NotAKey\", \"true\")", false},
	    {"config(\"border_width\", 7)\nconfig(\"window_gap\", 4)\nconfig(\"no_such.key\", 1)",
	     false},
	    {"config(\"keyboard.layout\", \"nosuchlayout\")", false},
	    {"config_for(\"later\", \"window_gap\", 5)\nrole(\"later\", {identity=\"G:H:I\"})",
	     true},
	    {"role(\"x\", {identity=\"G:H:I\", fallback=\"later\"})\n"
	     "role(\"later\", {identity=\"J:K:L\"})",
	     true},
	    {"group(\"g2\", {later=\"2\"})\nrole(\"later\", {identity=\"G:H:I\"})", true},
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		write_init_lua(base);
		REQUIRE(shale_lua_reload(&server));
		struct store_snapshot before = take_snapshot(&server);

		char text[1024];
		snprintf(text, sizeof(text),
			 "%sconfig(\"border_width\", 9)\n"
			 "role(\"side\", {identity=\"D:E:F\"})\n%s\n",
			 base, rows[i].tail);
		write_init_lua(text);
		if (shale_lua_reload(&server) != rows[i].loads) {
			fprintf(stderr, "FAIL %s: %s\n", rows[i].loads ? "refused" : "accepted",
				rows[i].tail);
			failures++;
		}
		struct store_snapshot after = take_snapshot(&server);
		if (!rows[i].loads &&
		    (!snapshot_equal(&before, &after) || server.config_error[0] == '\0')) {
			fprintf(stderr, "FAIL store changed or no error: %s\n", rows[i].tail);
			failures++;
		}
		free(before.binds);
		free(after.binds);
		teardown_server(&server);
	}
}

static struct shale_anim_profile_def profile_def(struct shale_server *server, const char *name) {
	struct shale_anim_profile_def def = {0};
	CHECK(shale_anim_profile_store_get(server, name, &def));
	return def;
}

/* profile(name, definition) extends each built-in profile kind by kind; a new name starts
 * from "default". A reload without the call restores the built-in. */
static void test_profile_extends_each_builtin(void) {
	static const char *const names[] = {"default",	"appear", "slide-right",
					    "slide-up", "skippy", "none"};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		struct shale_anim_profile_def builtin = profile_def(&server, names[i]);
		char lua[128];
		snprintf(lua, sizeof(lua),
			 "profile(\"%s\", {close={duration_ms=77}})\n"
			 "profile(\"custom\", {close={duration_ms=78}})\n",
			 names[i]);
		write_init_lua(lua);
		CHECK(shale_lua_reload(&server));
		struct shale_anim_profile_def def = profile_def(&server, names[i]);
		CHECK(def.close.duration_ms == 77);
		CHECK(def.open.duration_ms == builtin.open.duration_ms);
		CHECK(def.geometry.duration_ms == builtin.geometry.duration_ms);
		struct shale_anim_profile_def custom = profile_def(&server, "custom");
		CHECK(custom.close.duration_ms == 78);
		CHECK(custom.open.duration_ms == profile_def(&server, "default").open.duration_ms);

		write_init_lua("");
		CHECK(shale_lua_reload(&server));
		CHECK(profile_def(&server, names[i]).close.duration_ms ==
		      builtin.close.duration_ms);
		struct shale_anim_profile_def gone;
		CHECK(!shale_anim_profile_store_get(&server, "custom", &gone));
		teardown_server(&server);
	}
}

/* Each load builds a profile from the built-in, not from the previous load: a field that
 * init.lua no longer sets returns to its built-in value. A failed reload keeps the profile. */
static void test_profile_startup_reload_lifecycle(void) {
	struct shale_server server;
	setup_server(&server);
	struct shale_anim_profile_def builtin = profile_def(&server, "default");
	write_init_lua("profile(\"default\", {open={duration_ms=500}})\n"
		       "profile(\"p\", {open={duration_ms=501}})\n");
	shale_lua_init(&server);
	CHECK(server.config_error[0] == '\0');
	CHECK(profile_def(&server, "default").open.duration_ms == 500);
	CHECK(profile_def(&server, "p").open.duration_ms == 501);

	write_init_lua("profile(\"default\", {close={duration_ms=50}})\n"
		       "profile(\"p\", {close={duration_ms=51}})\n");
	CHECK(shale_lua_reload(&server));
	CHECK(profile_def(&server, "default").open.duration_ms == builtin.open.duration_ms);
	CHECK(profile_def(&server, "default").close.duration_ms == 50);
	CHECK(profile_def(&server, "p").open.duration_ms == builtin.open.duration_ms);
	CHECK(profile_def(&server, "p").close.duration_ms == 51);

	write_init_lua("profile(\"default\", {close={duration_ms=9}})\nerror(\"boom\")\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(profile_def(&server, "default").close.duration_ms == 50);
	CHECK(profile_def(&server, "p").close.duration_ms == 51);
	teardown_server(&server);
}

static int autostart_count(struct shale_server *server) {
	return wl_list_length(&server->autostart_commands);
}

/* autostart() commands stage on the startup load only; a reload adds none. */
static void test_autostart_runs_once(void) {
	struct shale_server server;
	setup_server(&server);
	write_init_lua("autostart({\"true\", \"true\"})\n");
	shale_lua_init(&server);
	CHECK(autostart_count(&server) == 2);
	shale_autostart_run(&server);
	CHECK(server.autostart_ran);

	write_init_lua("autostart(\"true\")\n");
	CHECK(shale_lua_reload(&server));
	CHECK(autostart_count(&server) == 2);
	shale_autostart_run(&server);
	CHECK(autostart_count(&server) == 2);
	teardown_server(&server);
}

int main(void) {
	make_tmpdir();

	test_bind_rule_config_staged_and_applied();
	test_reload_clears_removed_binds_preserves_shalec();
	test_reload_restores_defaults_keeps_ipc_entries();
	test_syntax_error_rejects_atomically();
	test_runtime_error_rejects_atomically();
	test_nonterminating_script_rejects_atomically();
	test_config_for_unknown_scope_rejects_whole_reload();
	test_missing_init_lua_is_not_an_error();
	test_startup_default_registers_binds();
	test_role_group_staged_and_applied();
	test_role_syntax_error_rejects_atomically();
	test_role_invalid_policy_rejects_whole_reload();
	test_group_over_member_limit_rejects_whole_reload();
	test_monitor_output_fields_validate_atomically();
	test_monitor_output_fields_stored();
	test_docs_example_loads_with_monitor_absent();
	test_docs_example_loads_with_monitor_present();
	test_startup_falls_back_to_default_after_failed_apply();
	test_config_schema_rejects_bad_values();
	test_over_limit_values_rejected();
	test_pcall_over_limit_stages_nothing();
	test_whole_candidate_validated_before_swap();
	test_profile_extends_each_builtin();
	test_profile_startup_reload_lifecycle();
	test_autostart_runs_once();

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_lua_config: all tests passed\n");
	return 0;
}
