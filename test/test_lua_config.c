// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "ipc.h"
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

struct module {
	const char *name;
	const char *lua;
};

static void write_module(struct module module) {
	char path[512];
	snprintf(path, sizeof(path), "%s/shale/%s.lua", tmpdir, module.name);
	FILE *f = fopen(path, "w");
	if (f == NULL) {
		fprintf(stderr, "failed to write %s\n", path);
		exit(1);
	}
	fputs(module.lua, f);
	fclose(f);
}

static void write_init_lua(const char *contents) {
	write_module((struct module){"init", contents});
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
	write_module((struct module){"common", "return {terminal = \"foot\"}\n"});
}

static void remove_module(const char *name) {
	char path[512];
	snprintf(path, sizeof(path), "%s/shale/%s.lua", tmpdir, name);
	unlink(path);
}

/* A monitor of the test, not of the heap, that the server knows. */
static void know_monitor(struct shale_server *server, struct shale_monitor *m) {
	if (m->identity[0] == '\0') {
		snprintf(m->identity, sizeof(m->identity), "%.80s:%.80s:%.80s", m->make, m->model,
			 m->serial);
	}
	wl_list_insert(&server->known_monitors, &m->known);
	shale_monitor_set_listed(server, m, true);
}

static void forget_monitors(struct shale_server *server) {
	struct shale_monitor *m, *next;
	wl_list_for_each_safe(m, next, &server->known_monitors, known) {
		if (m != server->nowhere) {
			shale_monitor_set_listed(server, m, false);
			wl_list_remove(&m->known);
		}
	}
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
	wl_list_init(&server->autostart_commands);
	shale_rule_init(server);
	shale_bindings_init(server);
	shale_scratchpad_init(server);
	shale_placement_init(server);
	shale_idle_init(server);
}

static void teardown_server(struct shale_server *server) {
	shale_placement_finish(server);
	/* autostart() spawns real children; reap them so their watch records are freed. */
	while (waitpid(-1, NULL, 0) > 0) {
	}
	shale_child_reap(server);
	/* Autostart entries are private to lua_apply.c; each starts with its list link. */
	while (!wl_list_empty(&server->autostart_commands)) {
		struct wl_list *link = server->autostart_commands.next;
		/* The list unlink in the loop body is invisible to the analyzer. */
		/* NOLINTNEXTLINE(clang-analyzer-unix.Malloc) */
		wl_list_remove(link);
		free(link);
	}
	shale_child_reap(server);
	shale_lua_finish(server);
	shale_bindings_finish(server);
	shale_idle_finish(server);
	shale_rule_remove_all(server);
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

static bool reported(struct shale_server *server, const char *line, const char *what) {
	for (int i = 0; i < server->config_errors.count && i < SHALE_MAX_CONFIG_ERRORS; i++) {
		const char *text = server->config_errors.text[i];
		if (strstr(text, line) != NULL && strstr(text, what) != NULL) {
			return true;
		}
	}
	return false;
}

/* The lines that are live, as in lines.h: "1 A,any; 2 @A". */
static const char *live_lines(struct shale_server *server) {
	static char text[4096];
	size_t used = 0;
	text[0] = '\0';
	for (size_t i = 0; i < server->line_count; i++) {
		const struct shale_section_line *line = &server->lines[i];
		used +=
		    (size_t)snprintf(text + used, sizeof(text) - used, "%s%s %s", i > 0 ? "; " : "",
				     line->workspace, line->each_external ? "@" : "");
		for (int k = 0; k < SHALE_PREFERENCES_MAX && line->screens[k][0] != '\0'; k++) {
			used += (size_t)snprintf(text + used, sizeof(text) - used, "%s%s",
						 k > 0 ? "," : "", line->screens[k]);
		}
	}
	return text;
}

#define DEFAULT_LINES "1 any; 2 any; 3 any; 4 any; 5 any; 6 any; 7 any; 8 any; 9 any; 0 any"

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
		       "workspace(\"web\", {\"laptop\"})\n");
	REQUIRE(shale_lua_reload(&server));
	CHECK(strcmp(shale_config_get(&server, "border_width"), "7") == 0);
	CHECK(strcmp(live_lines(&server), "web laptop") == 0);
	CHECK(shale_config_set(&server, "window_gap", "5"));
	CHECK(shale_rule_add(&server, "IpcOnly", "state=floating") != 0);

	write_init_lua("-- empty\n");
	REQUIRE(shale_lua_reload(&server));
	const char *border = shale_config_get(&server, "border_width");
	CHECK(border != NULL && strcmp(border, "2") == 0);
	CHECK(strcmp(live_lines(&server), DEFAULT_LINES) == 0);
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
	    /* A new long error in each round. */
	    "n = 1e6 while true do n = n + 1 pcall(require, \"big\") end\n",
	};
	write_module((struct module){"big", "error(string.rep(\"x\", 10000) .. n, 0)\n"});
	for (size_t i = 0; i < sizeof(hangs) / sizeof(hangs[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		write_init_lua("config(\"border_width\", \"3\")\n");
		CHECK(shale_lua_reload(&server));

		char script[256];
		snprintf(script, sizeof(script), "config(\"border_width\", \"77\")\n%s", hangs[i]);
		write_init_lua(script);
		struct timespec start, end; /* CPU time: other load must not count */
		clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &start);
		CHECK(!shale_lua_reload(&server));
		CHECK(strstr(server.config_errors.text[0], "init.lua:2: ") != NULL ||
		      strstr(server.config_errors.text[0], "stack overflow") != NULL);
		clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &end);
		double secs = (double)(end.tv_sec - start.tv_sec) +
			      (double)(end.tv_nsec - start.tv_nsec) / 1e9;
		CHECK(secs < 2.5);
		CHECK(strcmp(shale_config_get(&server, "border_width"), "3") == 0);
		teardown_server(&server);
	}
	remove_module("big");
}

static void test_config_for_unknown_scope_is_skipped(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("bind(\"super+d\", \"true\")\n"
		       "config_for(\"no-such-monitor\", \"border_width\", \"5\")\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(strstr(server.config_errors.text[0], "init.lua:2: ") != NULL);

	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+d") != NULL);
	free(list);

	teardown_server(&server);
}

static void test_missing_init_lua_is_not_an_error(void) {
	struct shale_server server;
	setup_server(&server);
	remove_module("init");

	CHECK(shale_lua_reload(&server));

	teardown_server(&server);
}

static void test_startup_default_registers_binds(void) {
	struct shale_server server;
	setup_server(&server);
	remove_module("init");

	shale_lua_init(&server);

	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+Return") != NULL);
	free(list);

	teardown_server(&server);
}

/* What workspace() and each() take. A refused call is one error with its line, and the rest of the
 * file applies: here a workspace "z". */
static void test_workspace_lines(void) {
	static const struct {
		const char *lua;
		const char *want;  /* the live lines before "z any", NULL: the file is refused */
		const char *error; /* NULL: the call is good */
	} rows[] = {
	    /* the two layouts of docs/configuration-and-features.md */
	    {"for _, n in ipairs{\"1\", \"2\"} do workspace(n, {\"primary\"}) end "
	     "for _, n in ipairs{\"4\", \"0\"} do workspace(n, {\"primary\"}, "
	     "{\"secondary\", \"primary\"}, {\"reference\", \"primary\"}) end",
	     "1 primary; 2 primary; 4 primary; 4 secondary,primary; 4 reference,primary; "
	     "0 primary; 0 secondary,primary; 0 reference,primary; ",
	     NULL},
	    {"for _, n in ipairs{\"1\", \"2\"} do "
	     "workspace(n, {\"laptop\"}, each(\"external\", \"laptop\")) end",
	     "1 laptop; 1 @laptop; 2 laptop; 2 @laptop; ", NULL},
	    {"workspace(\"1\", {\"any\"})", "1 any; ", NULL},
	    {"workspace(\"1\", {\"a\", \"b\", \"c\", \"any\"})", "1 a,b,c,any; ", NULL},
	    {"workspace(\"1\", each(\"external\"))", "1 @; ", NULL},
	    {"workspace(\"1\", {\"D:E:F\"}, {\"DP-1\"})", "1 D:E:F; 1 DP-1; ", NULL},
	    {"workspace(\"1\", {\"a\"}) workspace(\"1\", {\"b\", \"a\"})", "1 a; 1 b,a; ", NULL},
	    {"workspace(1, {\"a\"})", "1 a; ", NULL},

	    {"workspace(\"1\", {\"a\"}) workspace(\"1\", {\"a\", \"b\"})", "1 a; ",
	     "workspace('1', ...): two sections start with a"},
	    {"workspace(\"1\", {\"a\"}, {\"a\", \"b\"})", "", "two sections start with a"},
	    {"workspace(\"1\", each(\"external\"), each(\"external\", \"a\"))", "",
	     "two sections start with each()"},
	    {"workspace(\"1\")", "", "workspace('1', ...): needs 1 to 16 lists of screens"},
	    {"workspace()", "", "bad argument #1 to 'workspace'"},
	    {"workspace(\"\", {\"a\"})", "", "the name is empty, or has a ':' or '/'"},
	    {"workspace(\"a:b\", {\"a\"})", "", "the name is empty, or has a ':' or '/'"},
	    {"workspace(\"a/b\", {\"a\"})", "", "the name is empty, or has a ':' or '/'"},
	    {"workspace(\"1\", \"a\")", "", "a section must be a list of screens"},
	    {"workspace(\"1\", {\"b\"}, \"a\")", "", "a section must be a list of screens"},
	    {"workspace(\"1\", {first=\"a\"})", "", "a section must be a list of screens"},
	    {"workspace(\"1\", {})", "", "a section needs a screen"},
	    {"workspace(\"1\", {{\"a\"}})", "", "a screen must be a name"},
	    {"workspace(\"1\", {1})", "", "a screen must be a name"},
	    {"workspace(\"1\", {\"\"})", "", "a screen must be a name"},
	    {"workspace(\"1\", {\"a\", \"a\"})", "", "a section has 'a' twice"},
	    {"workspace(\"1\", each(\"internal\"))", "", "each() takes \"external\" first"},
	    {"workspace(\"1\", each())", "", "each() takes \"external\" first"},
	    {"workspace(\"1\", each(nil, \"a\"))", "", "each() takes \"external\" first"},
	    {"workspace(\"1\", each(\"external\", {\"a\"}))", "", "a screen must be a name"},
	    {"role(\"a\", {identity=\"D:E:F\"})", NULL, "a nil value"},
	    {"group(\"1\", {a=\"1\"})", NULL, "a nil value"},
	    {"monitor(\"D:E:F\", {desktop={\"1\"}})", "",
	     "monitor('D:E:F', ...): no field 'desktop'"},
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		char text[1024], want[512];
		snprintf(text, sizeof(text), "\n%s\nworkspace(\"z\", {\"any\"})\n", rows[i].lua);
		snprintf(want, sizeof(want), "%s%s",
			 rows[i].want != NULL ? rows[i].want : DEFAULT_LINES,
			 rows[i].want != NULL ? "z any" : "");
		write_init_lua(text);
		shale_lua_init(&server);
		bool good = rows[i].error == NULL
				? server.config_errors.count == 0
				: server.config_errors.count == 1 &&
				      reported(&server, "init.lua:2: ", rows[i].error);
		if (!good || strcmp(live_lines(&server), want) != 0) {
			fprintf(stderr, "FAIL %s: %d errors, '%s', lines '%s'\n", rows[i].lua,
				server.config_errors.count, server.config_errors.text[0],
				live_lines(&server));
			failures++;
		}
		teardown_server(&server);
	}
}

/* A reload that skips a workspace() call leaves the live sections, at their place. */
static void test_reload_keeps_skipped_workspace(void) {
	static const struct {
		const char *lua, *want;
	} rows[] = {
	    {"workspace(\"a\", {\"x\"}) workspace(\"b\", {5}) workspace(\"c\", {\"x\"})",
	     "a x; b x; b y; c x"},
	    {"workspace(\"c\", {\"x\"}) workspace(\"b\", {5})", "b x; b y; c x"},
	    {"workspace(\"new\", {\"x\"}) workspace(\"b\", {5})", "b x; b y; new x"},
	    {"workspace(\"b\", {5}) workspace(\"b\", {\"z\"})", "b z"},
	    {"workspace(\"new\", {5}) workspace(\"b\", {\"z\"})", "b z"},
	    {"workspace(\"a\", {\"x\"}", "a x; b x; b y; c x"}, /* the whole file is refused */
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		write_init_lua("workspace(\"a\", {\"x\"}) workspace(\"b\", {\"x\"}, {\"y\"}) "
			       "workspace(\"c\", {\"x\"})\n");
		CHECK(shale_lua_reload(&server));
		write_init_lua(rows[i].lua);
		CHECK(!shale_lua_reload(&server));
		if (strcmp(live_lines(&server), rows[i].want) != 0) {
			fprintf(stderr, "FAIL %s: lines '%s'\n", rows[i].lua, live_lines(&server));
			failures++;
		}
		teardown_server(&server);
	}
}

/* A name that no monitor() gives can be the port of a screen that comes later: a warning. */
static void test_unknown_screen_is_a_warning(void) {
	struct shale_server server;
	setup_server(&server);
	char log_path[512];
	snprintf(log_path, sizeof(log_path), "%s/unknown.log", tmpdir);
	shale_log_set_file(log_path);
	write_init_lua("workspace(\"1\", {\"desk\", \"any\"})\n"
		       "workspace(\"2\", {\"dekc\"}, {\"desk\"})\nworkspace(\"3\", {\"dekc\"})\n"
		       "monitor(\"D:E:F\", {name=\"desk\"})\n");
	CHECK(shale_lua_reload(&server));
	CHECK(server.config_errors.count == 0);
	shale_log_set_file(NULL);
	char text[4096] = {0};
	FILE *f = fopen(log_path, "r");
	REQUIRE(f != NULL);
	fread(text, 1, sizeof(text) - 1, f);
	fclose(f);
	unlink(log_path);
	const char *first = strstr(text, "init.lua:2: warning: workspace('2', ...): no monitor() "
					 "has the name 'dekc'");
	REQUIRE(first != NULL);
	CHECK(first == strstr(text, "init.lua:"));
	CHECK(strstr(first + strlen("init.lua:"), "init.lua:") == NULL); /* only once */
	teardown_server(&server);
}

static void test_monitor_output_fields_validate(void) {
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
	CHECK(list != NULL && strstr(list, "super+m") == NULL);
	CHECK(list != NULL && strstr(list, "super+n") != NULL);
	free(list);

	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {scale=1.25})\n");
	CHECK(shale_lua_reload(&server));
	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {scale=0.25})\n");
	CHECK(!shale_lua_reload(&server));
	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {transform=\"45\"})\n");
	CHECK(!shale_lua_reload(&server));
	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {enabled=\"false\"})\n");
	CHECK(!shale_lua_reload(&server));
	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {vrr=\"fullscreen\"})\n");
	CHECK(shale_lua_reload(&server));
	write_init_lua("monitor(\"DEL:U2720Q:ABC123\", {vrr=\"yes\"})\n");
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

/* A monitor with a long identity is found by it everywhere, also after the unplug. */
static void test_long_monitor_identity_matches_itself(void) {
	static const int lengths[] = {1, 63, 64, 118, 119, 246};
	for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		wl_list_init(&server.outputs);
		char make[248], identity[256];
		snprintf(make, sizeof(make), "%0*d", lengths[i], 0);
		snprintf(identity, sizeof(identity), "%s:E:F", make);
		char lua[1024];
		snprintf(lua, sizeof(lua),
			 "monitor(\"%s\", {scale=1.5, name=\"desk\"})\n"
			 "workspace(\"r\", {\"%s\"})\n"
			 "config_for(\"%s\", \"window_gap\", 12)\n",
			 identity, identity, identity);
		write_init_lua(lua);
		CHECK(shale_lua_reload(&server));

		struct wlr_output wlr_output = {
		    .name = "DP-1", .make = make, .model = "E", .serial = "F", .enabled = true};
		struct shale_output output = {.server = &server, .wlr_output = &wlr_output};
		wl_list_insert(&server.outputs, &output.link);
		struct shale_monitor *m =
		    shale_monitor_bind_output(&server, &output, "DP-1", (struct wlr_box){0});
		CHECK(m->desk != NULL && strcmp(m->desk->name, "r") == 0);
		struct shale_output_config c;
		CHECK(shale_monitor_profile_output_config(&server, &output, &c) && c.scale == 1.5);
		shale_monitor_profile_apply_logical(&server, &output);
		CHECK(strcmp(m->name, "desk") == 0);
		const char *gap = shale_config_get_for_monitor(&server, m, "window_gap");
		CHECK(gap != NULL && strcmp(gap, "12") == 0);
		struct ipc_selector sel = {.present = true, .ref = SEL_NAME};
		snprintf(sel.name, sizeof(sel.name), "%s", identity);
		CHECK(shale_output_resolve(&server, &sel) == &output);
		write_init_lua("config(\"window_gap\", #shale.monitors()[1])\n");
		CHECK(shale_lua_reload(&server));
		CHECK(atoi(shale_config_get(&server, "window_gap")) == lengths[i] + 4);
		m->output = NULL;
		CHECK(shale_monitor_matches_name(m, identity));

		teardown_server(&server);
	}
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
	know_monitor(&server, &monitor);
	shale_monitor_profile_apply_logical(&server, &output);
	CHECK(strcmp(monitor.name, "desk") == 0);
	const char *gap = shale_config_get_for_monitor(&server, &monitor, "window_gap");
	CHECK(gap != NULL && strcmp(gap, "12") == 0);

	forget_monitors(&server);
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
	struct shale_output output = {.server = &server, .monitor = &monitor};
	monitor.output = &output;
	know_monitor(&server, &monitor);
	write_docs_example();

	/* Startup, not reload: a rejected user file would fall back to the built-in defaults. */
	shale_lua_init(&server);
	CHECK(server.config_errors.count == 0);
	const char *gap = shale_config_get_for_monitor(&server, &monitor, "window_gap");
	CHECK(gap != NULL && strcmp(gap, "12") == 0);
	CHECK(strcmp(shale_config_get(&server, "window_gap"), "8") == 0);
	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+Return") != NULL);
	free(list);

	forget_monitors(&server);
	teardown_server(&server);
}

/* A user config is never replaced by the built-in one because of an error in it. The built-in
 * binds are added only when the load gives no bind at all, or when it had to be stopped. */
static void test_startup_keeps_what_loaded(void) {
	static const struct {
		const char *lua;
		const char *error;
		const char *border_width;
		bool user_bind;
	} rows[] = {
	    {"config(\"border_width\", 7)\nbind(\"super+x\", \"true\")\n"
	     "config_for(\"no-such-monitor\", \"window_gap\", 1)",
	     "init.lua:3: ", "7", true},
	    {"config(\"border_width\", 7)\nbind(\"super+x\", \"true\")\nerror(\"boom\")",
	     "init.lua:3: boom", "7", true},
	    {"config(\"border_width\", 7)\nbind(\"super+NotAKey\", \"true\")", "init.lua:2: ", "7",
	     false},
	    {"config(\"border_width\", 7)\nthis is not lua", "init.lua:2: ", "2", false},
	    {"config(\"border_width\", 7)\nbind(\"super+x\", \"true\")\nwhile true do end",
	     "exceeded 2 s", "2", false},
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		write_init_lua(rows[i].lua);
		shale_lua_init(&server);
		char *list = shale_bindings_list(&server);
		REQUIRE(list != NULL);
		if (server.config_errors.count != 1 ||
		    strstr(server.config_errors.text[0], rows[i].error) == NULL ||
		    strcmp(shale_config_get(&server, "border_width"), rows[i].border_width) != 0 ||
		    (strstr(list, "super+x") != NULL) != rows[i].user_bind ||
		    (strstr(list, "super+Return") != NULL) == rows[i].user_bind) {
			fprintf(stderr, "FAIL startup row %zu: %d errors, '%s', binds:\n%s", i,
				server.config_errors.count, server.config_errors.text[0], list);
			failures++;
		}
		free(list);
		teardown_server(&server);
	}
}

/* Every write goes through the typed schema in src/config.c: a bad key or value is reported and
 * skipped, and the rest of the file applies. */
static void test_config_schema_rejects_bad_values(void) {
	static const char *const bad[] = {
	    "config(\"no_such.key\", 5)",		 /* unknown key */
	    "config(\"border_width\", \"banana\")",	 /* not a number */
	    "config(\"border_width\", \"5px\")",	 /* trailing text */
	    "config(\"border_width\", \"99999999999\")", /* int overflow */
	    "config(\"border_width\", -1)",
	    "config(\"border_width\", 10001)",
	    "config(\"bindings.chain_timeout_ms\", -5)",
	    "config(\"shadow.offset_x\", -10001)",
	    "config(\"border_width\", 1e20)", /* Lua writes 1e+20 */
	    "config(\"keyboard.repeat_rate\", 1001)",
	    "config(\"input.accel_speed\", 1.5)",
	    "config(\"input.accel_profile\", \"fast\")",
	    "config(\"presel_feedback_mode\", \"over\")",
	    "input(\"type:mouse\", {natural_scroll = true})",
	    "input(\"A: B Touchpad\", {tablet_output = \"DP-1\"})",
	    "input(\"A: B Touchpad\", {scroll_speed = 101})",
	    "input(\"\", {natural_scroll = true})",
	    "config(\"blur.tiled_backdrop\", \"wallpaper exact\")", /* two of its words */
	    "config(\"overview.mode\", \"\")",
	    "config(\"overview.filter\", \"current\")",
	    "config(\"pointer_modifier\", \"mod2\")", /* Num Lock never counts */
	    "config(\"pointer_action1\", \"resize\")",
	    "config(\"pointer_action2\", \"moves\")",
	    "config(\"pointer_action3\", \"close\")",
	    "config(\"split_ratio\", 0/0)", /* NaN */
	    "config(\"split_ratio\", 1/0)", /* inf */
	    "config(\"split_ratio\", \"0.5x\")",
	    "config(\"blur.enabled\", \"maybe\")",
	    "config(\"focused_border_color\", \"#12345\")",
	    "config(\"focused_border_color\", \"#12345G\")",
	    "config(\"focused_border_color\", \"red\")",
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
		snprintf(text, sizeof(text), "%s\nbind(\"super+q\", \"true\")\n", bad[i]);
		write_init_lua(text);
		if (shale_lua_reload(&server)) {
			fprintf(stderr, "FAIL accepted: %s\n", bad[i]);
			failures++;
		}
		CHECK(server.config_errors.count == 1);
		CHECK(strstr(server.config_errors.text[0], "init.lua:1: ") != NULL);
		/* A skipped key keeps its live value; a key that the file drops does not. */
		const char *width = shale_config_get(&server, "border_width");
		bool skipped = strncmp(bad[i], "config_for", 10) != 0 &&
			       strstr(bad[i], "border_width") != NULL;
		CHECK(width != NULL && strcmp(width, skipped ? "3" : "2") == 0);
		CHECK(shale_config_get(&server, "no_such.key") == NULL);
		CHECK(shale_bindings_find(&server, "super+q") != NULL);
		teardown_server(&server);
	}

	struct shale_server server;
	setup_server(&server);
	write_init_lua("config{border_width = 4, split_ratio = 0.25, [\"blur.enabled\"] = true}\n"
		       "config(\"focused_border_color\", \"#11223344\")\n"
		       "config(\"normal_border_color\", \"#aabbcc\")\n"
		       "config(\"keyboard.layout\", \"\")\n"
		       "config(\"animation.layer.dunst\", \"slide-right\")\n"
		       "config(\"mirror.DEL:U2720Q:ABC123\", \"primary\")\n"
		       "config(\"input.accel_speed\", -0)\n"
		       "config(\"shadow.offset_x\", -4)\n"
		       "config{[\"overview.mode\"] = \"switch\", pointer_action3 = \"none\"}\n"
		       "config_for(\"DEL:U2720Q:ABC123\", \"border_width\", 6)\n");
	CHECK(shale_lua_reload(&server));
	CHECK(strcmp(shale_config_get(&server, "border_width"), "4") == 0);
	CHECK(strcmp(shale_config_get(&server, "animation.layer.dunst"), "slide-right") == 0);
	const char *mirror = shale_config_get(&server, "mirror.DEL:U2720Q:ABC123");
	CHECK(mirror != NULL && strcmp(mirror, "primary") == 0);
	teardown_server(&server);
}

/* One row per fixed buffer on the Lua path. The snippet sees `s`, a string of n fill bytes, and
 * n itself. n = max loads; n = max + 1 is skipped with the line named and the rest applied. */
static void test_over_limit_values_rejected(void) {
	static const struct {
		const char *snippet;
		char fill;
		size_t max;
	} rows[] = {
	    {"bind(\"super+q\", s)", 'a', 255},
	    {"bind(s .. \"a\", \"true\")", '~', 254},
	    {"rule(s, {state=\"floating\"})", 'a', 255},
	    {"rule(\"x\", {desktop=s})", 'a', 503}, /* "desktop=" + s fills options[512] */
	    {"config(\"scratchpad.default\", s)", 'a', 255},
	    {"config{[\"scratchpad.default\"] = s}", 'a', 255},
	    {"config(\"animation.layer.\" .. s, \"x\")", 'a', 111},
	    {"config_for(\"A:B:\" .. s, \"border_width\", 1)", 'a', 251},
	    {"config_for(\"A:B:C\", \"animation.layer.\" .. s, \"x\")", 'a', 39},
	    {"profile(s, {})", 'a', 63},
	    {"profile(\"p\", {open={curve=s .. \"linear\"}})", ' ', 121},
	    {"monitor(\"A:B:\" .. s, {scale=1})", 'a', 251},
	    {"monitor(\"A:B:C\", {mode=\"1920x1080@60.\" .. s})", '0', 50},
	    {"monitor(\"A:B:C\", {name=s})", 'a', 127},
	    {"workspace(s, {\"a\"})", 'a', 63},
	    {"workspace(\"g\", {\"a\", s})", 'a', 255},
	    {"workspace(\"g\", each(\"external\", s))", 'a', 255},
	    {"local t = {} for i = 1, n do t[i] = \"d\" .. i end workspace(\"g\", t)", 'a', 4},
	    {"local t = {} for i = 1, n do t[i] = {\"d\" .. i} end workspace(\"g\", unpack(t))",
	     'a', 16},
	    {"autostart(s)", 'a', 511},
	    {"idle({{timeout_ms=1, action=s}})", 'a', 255},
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
			CHECK(width != NULL && strcmp(width, "5") == 0);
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
	    "pcall(workspace, \"g\", {\"a\"}, {s})",
	    "pcall(workspace, s, {\"a\"})",
	    "pcall(bind, s:sub(1, 300), \"foot\")",
	    "pcall(bind, \"super+y\", s)",
	    "pcall(config, \"scratchpad.default\", s)",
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
		const char *profile = shale_config_get(&server, "scratchpad.default");
		if (rule_count(&server) != 0 || strcmp(live_lines(&server), DEFAULT_LINES) != 0 ||
		    binds == NULL || strcmp(binds, want) != 0 ||
		    !wl_list_empty(&server.autostart_commands) || server.idle.entry_count != 1 ||
		    server.idle.entries[0].timeout_ms != 1000 ||
		    strcmp(shale_config_get(&server, "border_width"), "5") != 0 ||
		    profile == NULL || profile[0] != '\0') {
			fprintf(stderr, "FAIL staged after pcall: %s\n", rows[i]);
			failures++;
		}
		free(binds);
	}
	free(want);
	teardown_server(&server);
}

/* One bad item on line 2 is reported with its line, and all other items of the file apply. */
static void test_bad_item_is_skipped(void) {
	static const struct {
		const char *line;
		const char *error;
		const char *kept_bind; /* a bind that the bad line still adds */
	} rows[] = {
	    {"bind(\"super+NotAKey\", \"true\")", "NotAKey", NULL},
	    {"bind(\"super+c\")", "bad argument #2 to 'bind'", NULL},
	    {"bind(\"super+c\", \"true\", {no_such=1})", "no_such", "super+c"},
	    {"bind(\"super+c\", \"true\", {repeat_delay_ms=-1})", "repeat_delay_ms", "super+c"},
	    {"config{[\"no_such.key\"]=1, [\"window_gap_inner\"]=4}",
	     "config: unknown config key 'no_such.key'", NULL},
	    {"config(\"window_gap\", {})", "window_gap", NULL},
	    {"config(\"keyboard.layout\", \"nosuchlayout\")", "nosuchlayout", NULL},
	    {"config_for(\"\", \"window_gap\", 1)", "scope", NULL},
	    {"rule(\"x\", {title={}})", "title", NULL},
	    {"rule(\"x\")", "bad argument #2 to 'rule'", NULL},
	    {"rule(\"x\", {no_such=1, sticky=true})", "no option 'no_such'", NULL},
	    {"rule(\"x\", {state=\"floaty\"})", "state", NULL},
	    {"rule(\"x\", {layer=\"top\"})", "layer", NULL},
	    {"rule(\"x\", {sticky=\"maybe\"})", "sticky", NULL},
	    {"rule(\"x\", {opacity=\"half\"})", "opacity", NULL},
	    {"rule(\"x\", {corner=-1})", "corner", NULL},
	    {"rule(\"x\", {desktop=\"two words\"})", "desktop", NULL},
	    {"rule(\"x\", {size=\"800\"})", "size", NULL},
	    {"rule(\"x\", {size=\"800x\"})", "size", NULL},
	    {"rule(\"x\", {size=\"0x600\"})", "size", NULL},
	    {"rule(\"x\", {size=\"101%x5\"})", "size", NULL},
	    {"rule(\"x\", {size=\"800x600px\"})", "size", NULL},
	    {"rule(\"x\", {position=\"20\"})", "position", NULL},
	    {"rule(\"x\", {position=\"20x40\"})", "position", NULL},
	    {"rule(\"x\", {position=\"-5%,0\"})", "position", NULL},
	    {"rule(\"x\", {idle_inhibit=true})", "idle_inhibit", NULL},
	    {"rule(\"x\", {activation=\"on\"})", "activation", NULL},
	    {"rule(\"x\", {animation_curve=\"bogus\"})", "animation_curve", NULL},
	    {"config(\"animation.curve\", \"bogus\")", "animation.curve", NULL},
	    {"profile(\"x\", {open={curve=\"cubic-bezier(9,0,1,1)\"}})",
	     "profile('x', ...) open: invalid curve", NULL},
	    {"monitor(\"G:H:I\", {hdr=true, scale=1})", "monitor('G:H:I', ...): no field 'hdr'",
	     NULL},
	    {"monitor(\"G:H:I\", {mode=1920})", "mode", NULL},
	    {"monitor(\"G:H:I\", {pos={1}})", "pos", NULL},
	    {"workspace(\"x\", {5})", "workspace('x', ...)", NULL},
	    {"profile(\"x\", {no_kind={}})", "no_kind", NULL},
	    {"profile(\"x\", {open={duration=5}})", "duration", NULL},
	    {"profile(\"x\", {open={duration_ms=\"long\"}})", "duration_ms", NULL},
	    {"profile(\"x\", {open={tracks={\"no_track\"}}})",
	     "profile('x', ...) open: no track 'no_track'", NULL},
	    {"autostart({{}, \"true\"})", "autostart", NULL},
	    {"autostart({cmd=\"foo\"})", "autostart(): commands must be a list", NULL},
	    {"idle({timeout_ms=5, action=\"dim\"})", "idle(): stages must be a list", NULL},
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		char text[1024];
		snprintf(
		    text, sizeof(text),
		    "config(\"border_width\", 7)\n%s\n"
		    "bind(\"super+z\", \"true\") rule(\"foot\", {state=\"floating\"}) "
		    "autostart(\"true\") workspace(\"g\", {\"a\"}) "
		    "monitor(\"D:E:F\", {scale=2}) idle({{timeout_ms=1000, action=\"dim\"}})\n",
		    rows[i].line);
		write_init_lua(text);
		shale_lua_init(&server);
		if (server.config_errors.count != 1 ||
		    !reported(&server, "init.lua:2: ", rows[i].error) ||
		    strcmp(shale_config_get(&server, "border_width"), "7") != 0 ||
		    shale_bindings_find(&server, "super+z") == NULL ||
		    (rows[i].kept_bind != NULL &&
		     shale_bindings_find(&server, rows[i].kept_bind) == NULL) ||
		    rule_count(&server) < 1 || strcmp(live_lines(&server), "g a") != 0 ||
		    wl_list_empty(&server.monitor_profiles) ||
		    wl_list_empty(&server.autostart_commands) || server.idle.entry_count != 1) {
			fprintf(stderr, "FAIL %s: %d errors, '%s'\n", rows[i].line,
				server.config_errors.count, server.config_errors.text[0]);
			failures++;
		}
		teardown_server(&server);
	}
}

/* An item that a reload skips keeps its live value; the idle list stays as a whole. */
static void test_live_items_stay(void) {
	struct shale_server server;
	setup_server(&server);
	struct shale_monitor monitor = {.id = 1, .session_suspended = true};
	snprintf(monitor.make, sizeof(monitor.make), "A");
	snprintf(monitor.model, sizeof(monitor.model), "B");
	snprintf(monitor.serial, sizeof(monitor.serial), "C");
	know_monitor(&server, &monitor);
	write_init_lua(
	    "bind(\"super+a\", \"live\", {repeat_delay_ms=70})\n"
	    "bind(\"super+b\", \"live\", {repeat_delay_ms=80})\n"
	    "rule(\"foot\", {state=\"floating\", opacity=0.5})\n"
	    "rule(\"mpv\", {opacity=0.4})\nrule(\"vlc\", {opacity=0.6})\nrule(\"*\", "
	    "{opacity=0.3})\n"
	    "config{border_width=7, [\"keyboard.layout\"]=\"ru\", "
	    "[\"keyboard.variant\"]=\"phonetic\"}\n"
	    "config_for(\"A:B:C\", \"border_width\", 8)\nconfig_for(\"D:E:F\", \"border_width\", "
	    "9)\n"
	    "monitor(\"D:E:F\", {scale=2, transform=\"90\"})\n"
	    "workspace(\"g\", {\"side\"}, {\"base\", \"side\"})\n"
	    "profile(\"p\", {open={duration_ms=71}, close={duration_ms=72, curve=\"linear\"}})\n"
	    "idle({{timeout_ms=1000, action=\"dim\"}, {timeout_ms=2000, action=\"lock\"}})\n");
	REQUIRE(shale_lua_reload(&server));

	write_init_lua(
	    "local long = string.rep(\"a\", 600)\nbind(\"super+a\", long)\n"
	    "bind(\"super+b\", \"new\", {repeat_delay_ms=\"x\"})\n"
	    "rule(\"foot\", {state=\"tiled\", opacity=\"half\"})\n"
	    "rule(\"mpv\", {desktop=long})\nrule(\"vlc\", {desktop=long})\nrule(\"*\", "
	    "{opacity=0.2})\n"
	    "config{border_width=\"x\", window_gap=3, [\"keyboard.layout\"]=\"nosuchlayout\"}\n"
	    "config_for(\"A:B:C\", \"border_width\", \"x\")\n"
	    "config_for(\"D:E:F\", \"border_width\", \"x\")\n"
	    "monitor(\"D:E:F\", {scale=99, transform=\"180\"})\n"
	    "workspace(\"g\", {\"side\"}, {1})\n"
	    "profile(\"p\", {open={duration_ms=\"x\"}, close={duration_ms=73, curve=\"bogus\"}})\n"
	    "idle({{timeout_ms=500, action=\"dim\"}, {timeout_ms=\"x\", action=\"lock\"}})\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(server.config_errors.count == 14);

	struct shale_binding *b = shale_bindings_find(&server, "super+a");
	CHECK(b != NULL && strcmp(b->command_argv[2], "live") == 0 && b->repeat_delay_ms == 70);
	b = shale_bindings_find(&server, "super+b");
	CHECK(b != NULL && strcmp(b->command_argv[2], "new") == 0 && b->repeat_delay_ms == 80);
	static const char *const options[][2] = {{"foot", "opacity=0.5"},
						 {"mpv", "opacity=0.4"},
						 {"vlc", "opacity=0.6"},
						 {"*", "opacity=0.2"}};
	size_t n = 0;
	struct shale_rule *r;
	wl_list_for_each(r, &server.rules.rules, link) { /* the order decides which rule wins */
		CHECK(n < 4 && strcmp(r->pattern, options[n][0]) == 0 &&
		      strstr(r->options, options[n][1]) != NULL);
		n++;
	}
	CHECK(n == 4);
	CHECK(strcmp(shale_config_get(&server, "border_width"), "7") == 0);
	CHECK(strcmp(shale_config_get(&server, "window_gap"), "3") == 0);
	CHECK(strcmp(shale_config_get(&server, "keyboard.layout"), "ru") == 0);
	CHECK(strcmp(shale_config_get(&server, "keyboard.variant"), "phonetic") == 0);
	CHECK(strcmp(shale_config_get_for_monitor(&server, &monitor, "border_width"), "8") == 0);
	struct wlr_output wlr_output = {
	    .name = "DP-1", .make = "D", .model = "E", .serial = "F", .enabled = true};
	struct shale_monitor late = {.id = 2};
	struct shale_output output = {.server = &server, .wlr_output = &wlr_output};
	struct shale_output_config c;
	CHECK(shale_monitor_profile_output_config(&server, &output, &c));
	CHECK(c.scale == 2 && c.transform == WL_OUTPUT_TRANSFORM_180);
	output.monitor = &late;
	shale_monitor_profile_apply_logical(&server, &output);
	CHECK(strcmp(shale_config_get_for_monitor(&server, &late, "border_width"), "9") == 0);
	CHECK(strcmp(live_lines(&server), "g side; g base,side") == 0);
	struct shale_anim_profile_def def;
	CHECK(shale_anim_profile_store_get(&server, "p", &def) && def.open.duration_ms == 71 &&
	      def.close.duration_ms == 73 && def.close.curve.kind == SHALE_CURVE_LINEAR);
	CHECK(server.idle.entry_count == 2 && server.idle.entries[0].timeout_ms == 1000);

	forget_monitors(&server);
	teardown_server(&server);
}

/* The owner's config: one module per topic, each with a setup() that init.lua calls. The setup
 * writes V, so a test sees which text of the module ran. */
static const struct module owner_modules[] = {
    {"config", "config(\"border_width\", V)"},
    {"motion", "profile(\"p\", {open={duration_ms=V}})"},
    {"monitors", "monitor(\"D:E:F\", {pos={V, 0}})"},
    {"rules", "rule(\"foot\", {corner=V})"},
    {"keybinds", "bind(\"super+F\" .. V, \"true\") "
		 "for _, w in ipairs(WORKSPACES) do bind(\"super+\" .. w, \"true\") end"},
    {"autostart", "autostart(\"exit \" .. V)"},
    {"idle", "idle({{timeout_ms=V, action=\"dim\"}})"},
};

#define OWNER_MODULE_COUNT (sizeof(owner_modules) / sizeof(owner_modules[0]))
#define OWNER_MONITORS 2
#define OWNER_AUTOSTART 5

#define BREAK_SETUP "error(\"boom\")"

/* broken is Lua code for the module body, or BREAK_SETUP for the end of its setup(). */
static void write_owner_module(size_t i, int v, const char *broken) {
	bool in_setup = strcmp(broken, BREAK_SETUP) == 0;
	const char *head = "";
	if (strcmp(owner_modules[i].name, "keybinds") == 0) {
		head = "local WORKSPACES = require(\"monitors\").WORKSPACES\n";
	}
	char text[1024];
	snprintf(text, sizeof(text),
		 "local V = %d\n%slocal M = {WORKSPACES = {tostring(V)}}\n%s\n"
		 "function M.setup() %s %s end\nreturn M\n",
		 v, head, in_setup ? "" : broken, owner_modules[i].lua, in_setup ? broken : "");
	write_module((struct module){owner_modules[i].name, text});
}

/* The V that the live config has from module i, or 0. */
static int owner_value(struct shale_server *server, size_t i) {
	struct shale_anim_profile_def def;
	const struct shale_monitor_profile_value *pos;
	struct shale_rule *r;
	char combo[16];
	switch (i) {
	case 0:
		return atoi(shale_config_get(server, "border_width"));
	case 1:
		return shale_anim_profile_store_get(server, "p", &def) ? (int)def.open.duration_ms
								       : 0;
	case OWNER_MONITORS:
		pos = shale_monitor_profile_find(
		    server, "D:E:F",
		    &(struct shale_monitor_profile_value){.field = MON_PROFILE_POS});
		return pos != NULL ? pos->x : 0;
	case 3:
		wl_list_for_each(r, &server->rules.rules, link) {
			return atoi(r->options + strlen("corner="));
		}
		return 0;
	case 4:
		for (int v = 5; v <= 9; v++) {
			snprintf(combo, sizeof(combo), "super+F%d", v);
			if (shale_bindings_find(server, combo) != NULL) {
				return v;
			}
		}
		return 0;
	case OWNER_AUTOSTART:
		return wl_list_length(&server->autostart_commands);
	default:
		return server->idle.entry_count == 1 ? (int)server->idle.entries[0].timeout_ms : 0;
	}
}

static bool has_workspace_bind(struct shale_server *server, int v) {
	char combo[16];
	snprintf(combo, sizeof(combo), "super+%d", v);
	return shale_bindings_find(server, combo) != NULL;
}

/* Each module in turn is broken, at startup and on two reloads: every other module has its new
 * effect, and on a reload the broken one keeps its live effect. An error in setup() keeps what it
 * set at startup, and the whole live config on a reload. */
static void test_owner_config_survives_each_broken_module(void) {
	static const char *const breaks[] = {
	    "this is not lua", "bind(\"super+F12\", \"true\") error(\"boom\")", BREAK_SETUP, NULL};
	char init[512] = "";
	for (size_t i = 0; i < OWNER_MODULE_COUNT; i++) {
		size_t used = strlen(init);
		snprintf(init + used, sizeof(init) - used, "require(\"%s\").setup()\n",
			 owner_modules[i].name);
	}
	write_init_lua(init);
	for (size_t row = 0; row < OWNER_MODULE_COUNT * 8; row++) {
		size_t broken = row / 8;
		const char *how = breaks[row % 4];
		bool in_setup = row % 4 == 2;
		bool startup = row % 8 < 4;
		struct shale_server server;
		setup_server(&server);
		/* Load 5 is good (a startup row has none), 6 and 7 are broken, 8 is repaired. */
		for (int v = startup ? 7 : 5; v <= 8; v++) {
			bool is_broken = v == 6 || v == 7;
			for (size_t i = 0; i < OWNER_MODULE_COUNT; i++) {
				write_owner_module(i, v,
						   i == broken && is_broken && how ? how : "");
			}
			if (is_broken && how == NULL) {
				remove_module(owner_modules[broken].name);
			}
			if (v == (startup ? 7 : 5)) {
				shale_lua_init(&server);
				server.autostart_ran = true;
			} else {
				CHECK(shale_lua_reload(&server) == !is_broken);
			}
			int others = v, own = v;
			if (is_broken && in_setup && !startup) {
				others = own = 5;
			} else if (is_broken && !in_setup) {
				own = startup ? 0 : 5;
			}
			for (size_t i = 0; i < OWNER_MODULE_COUNT; i++) {
				int want = i == broken ? own : others;
				if (i == 0 && want == 0) {
					want = 2; /* the default */
				}
				if (i == OWNER_AUTOSTART) { /* only the first load stages it */
					want = !(startup && !in_setup && broken == OWNER_AUTOSTART);
				}
				int got = owner_value(&server, i);
				if (got != want) {
					fprintf(stderr,
						"FAIL %s broken by '%s', load %d: %s has %d, "
						"want %d\n",
						owner_modules[broken].name, how ? how : "no file",
						v, owner_modules[i].name, got, want);
					failures++;
				}
			}
			int workspace = broken == OWNER_MONITORS ? own : others;
			CHECK(workspace == 0 || has_workspace_bind(&server, workspace));
			CHECK(server.config_errors.count == (is_broken ? 1 : 0));
			CHECK(shale_bindings_find(&server, "super+F12") == NULL);
		}
		teardown_server(&server);
	}
	for (size_t i = 0; i < OWNER_MODULE_COUNT; i++) {
		remove_module(owner_modules[i].name);
	}
}

/* At startup only a call from init.lua itself is caught: a pcall sees the error as before. */
static void test_pcall_sees_an_error_in_setup(void) {
	struct shale_server server;
	setup_server(&server);
	write_module((struct module){"inner", "return {setup = function() error(\"boom\") end}\n"});
	write_module((struct module){
	    "outer",
	    "local inner = require(\"inner\")\nreturn {setup = function()\n"
	    "if not pcall(function() inner.setup() end) then bind(\"super+1\", \"true\") end\n"
	    "inner.setup()\nend}\n"});
	write_init_lua(
	    "if not pcall(require(\"inner\").setup) then bind(\"super+2\", \"true\") end\n"
	    "require(\"outer\").setup().next()\nbind(\"super+3\", \"true\")\n");
	shale_lua_init(&server);
	CHECK(server.config_errors.count == 1);
	CHECK(reported(&server, "init.lua:2: ", "inner.lua:1: boom"));
	CHECK(shale_bindings_find(&server, "super+1") != NULL);
	CHECK(shale_bindings_find(&server, "super+2") != NULL);
	CHECK(shale_bindings_find(&server, "super+3") != NULL);
	teardown_server(&server);
}

/* Modules outside setup(): what a failed module set before its error goes, a module that it loaded
 * stays, and a later require does not run or report it again. */
static void test_failed_module_is_skipped(void) {
	struct shale_server server;
	setup_server(&server);
	write_module((struct module){"inner", "bind(\"super+1\", \"true\")\n"
					      "rule(\"inner\", {state=\"floating\"})\n"});
	write_module((struct module){
	    "raises", "bind(\"super+2\", \"true\")\nrule(\"raises\", {state=\"floating\"})\n"
		      "rule(\"live\", {title={}})\nrequire(\"inner\")\nerror(\"boom\")\n"});
	write_init_lua(
	    "local s = require(\"raises\")\nassert(require(\"raises\") == s)\n"
	    "require(\"inner\")\nrequire(\"missing\")\n"
	    "if not pcall(require, \"optional\") then bind(\"super+3\", \"true\") end\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(server.config_errors.count == 3);
	CHECK(reported(&server, "raises.lua:3: ", "title"));
	CHECK(reported(&server, "init.lua:1: ", "raises.lua:5: boom"));
	CHECK(reported(&server, "init.lua:4: ", "module 'missing' not found"));
	CHECK(shale_bindings_find(&server, "super+1") != NULL);
	CHECK(shale_bindings_find(&server, "super+2") == NULL);
	CHECK(shale_bindings_find(&server, "super+3") != NULL);
	CHECK(rule_count(&server) == 1);

	/* Two modules that need each other end in an error, not in a loop. */
	write_module((struct module){"inner", "require(\"raises\")\n"});
	write_module((struct module){"raises", "require(\"inner\")\n"});
	write_init_lua("require(\"raises\")\nbind(\"super+4\", \"true\")\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(shale_bindings_find(&server, "super+4") != NULL);

	/* The text that worked needs a module that now fails: the live config stays whole. */
	write_module((struct module){"inner", "bind(\"super+5\", \"true\") return {n = 1}\n"});
	write_module((struct module){"raises", "bind(\"super+\" .. 5 + require(\"inner\").n, "
					       "\"true\")\n"});
	write_init_lua("require(\"raises\")\n");
	REQUIRE(shale_lua_reload(&server));
	write_module((struct module){"inner", "return {}\n"});
	CHECK(!shale_lua_reload(&server));
	CHECK(shale_bindings_find(&server, "super+5") != NULL);
	CHECK(shale_bindings_find(&server, "super+6") != NULL);
	teardown_server(&server);
}

/* A module that loads another one, then raises: the place of the inner module's skipped rule does
 * not depend on the rules of the outer one, which go. */
static void test_skipped_rule_outlives_the_outer_module(void) {
	struct shale_server server;
	setup_server(&server);
	write_module((struct module){"inner", "rule(\"foot\", {opacity=0.5})\n"});
	write_module((struct module){"outer", "rule(\"a\", {corner=1}) rule(\"b\", {corner=2})\n"
					      "require(\"inner\")\n"});
	write_init_lua("require(\"outer\")\n");
	REQUIRE(shale_lua_reload(&server));

	write_module(
	    (struct module){"inner", "rule(\"foot\", {desktop=string.rep(\"x\", 600)})\n"});
	write_module((struct module){"outer", "rule(\"a\", {corner=1}) rule(\"b\", {corner=2})\n"
					      "require(\"inner\")\nerror(\"boom\")\n"});
	for (int i = 0; i < 3; i++) {
		CHECK(!shale_lua_reload(&server));
		CHECK(server.config_errors.count == 2);
		CHECK(rule_count(&server) == 3);
		bool kept = false;
		struct shale_rule *r;
		wl_list_for_each(r, &server.rules.rules, link) {
			kept |= strcmp(r->pattern, "foot") == 0 &&
				strcmp(r->options, "opacity=0.5") == 0;
		}
		CHECK(kept);
	}
	teardown_server(&server);
}

/* The stand-in of a failed module is an empty value for the config, and never one for shale. */
static void test_stand_in_of_a_failed_module(void) {
	static const struct {
		const char *line;
		int errors; /* besides the module itself */
	} rows[] = {
	    {"for _ in pairs(s.list) do error(\"x\") end s.a.b(1).c = 2 assert(#s == 0)", 0},
	    {"for _ in s.each() do error(\"x\") end", 0},
	    {"bind(\"super+\" .. s.key .. \"x\", \"true\")", 1},
	    {"bind(\"super+c\", \"true\", s)", 1},
	    {"idle(s)", 1},
	    {"idle({s})", 1},
	    {"idle({{timeout_ms=s.min * 60, action=\"dim\"}})", 1},
	    {"config(s)", 1},
	    {"config{border_width=s.width}", 1},
	    {"config_for(\"A:B:C\", s)", 1},
	    {"rule(\"foot\", s)", 1},
	    {"rule(\"foot\", {corner=s.corner})", 1},
	    {"monitor(\"D:E:F\", s)", 1},
	    {"monitor(\"D:E:F\", {pos=s.pos})", 1},
	    {"profile(\"p\", s)", 1},
	    {"profile(\"p\", {open=s.open})", 1},
	    {"profile(\"p\", {open={tracks=s.tracks}})", 1},
	    {"workspace(\"g\", s)", 1},
	    {"workspace(\"g\", {s.screen})", 1},
	    {"workspace(s.name, {\"b\"})", 1},
	    {"autostart(s)", 1},
	    {"autostart({s})", 1},
	};
	remove_module("gone");
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		write_init_lua("config(\"border_width\", 5) rule(\"foot\", {corner=5}) "
			       "monitor(\"D:E:F\", {pos={5, 0}}) "
			       "profile(\"p\", {open={duration_ms=5}}) workspace(\"g\", {\"a\"}) "
			       "idle({{timeout_ms=5, action=\"lock\"}})\n");
		REQUIRE(shale_lua_reload(&server));
		char text[512];
		snprintf(text, sizeof(text),
			 "local s = require(\"gone\")\n%s\n"
			 "bind(\"super+z\", \"true\")\n",
			 rows[i].line);
		write_init_lua(text);
		shale_lua_reload(&server);
		bool live = true;
		if (strstr(rows[i].line, "idle(") != NULL) {
			live = owner_value(&server, 6) == 5;
		} else if (strstr(rows[i].line, "config{") != NULL) {
			live = owner_value(&server, 0) == 5;
		} else if (strstr(rows[i].line, "rule(") != NULL) {
			live = owner_value(&server, 3) == 5;
		} else if (strstr(rows[i].line, "monitor(") != NULL) {
			live = owner_value(&server, OWNER_MONITORS) == 5;
		} else if (strstr(rows[i].line, "profile(\"p\", s)") != NULL ||
			   strstr(rows[i].line, "open=s") != NULL) {
			live = owner_value(&server, 1) == 5;
		} else if (strstr(rows[i].line, "workspace(\"g") != NULL) {
			live = strcmp(live_lines(&server), "g a") == 0;
		}
		if (server.config_errors.count != 1 + rows[i].errors || !live ||
		    shale_bindings_find(&server, "super+z") == NULL) {
			fprintf(stderr, "FAIL %s: %d errors, live %d, '%s'\n", rows[i].line,
				server.config_errors.count, live, server.config_errors.text[1]);
			failures++;
		}
		teardown_server(&server);
	}
}

/* pcall(require) of an optional module: one that worked and now fails is an error, and the text
 * that worked runs. One that never loaded is the config's own business. */
static void test_pcall_require_keeps_what_worked(void) {
	static const char *const broken[] = {
	    "this is not lua\n", "error(\"boom\")\n", NULL, "require(\"opt\")\n",
	    "error(\"loop or previous error loading module x\")\n"};
	static const char init[] = "local ok, m = pcall(require, \"opt\")\n"
				   "assert(not pcall(require, \"gone\"))\n"
				   "bind(\"super+2\", ok and m.cmd or \"fallback\")\n";
	remove_module("gone");
	for (size_t i = 0; i < sizeof(broken) / sizeof(broken[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		write_init_lua(init);
		remove_module("opt");
		CHECK(shale_lua_reload(&server));
		struct shale_binding *b = shale_bindings_find(&server, "super+2");
		CHECK(b != NULL && strcmp(b->command_argv[2], "fallback") == 0);

		write_module((struct module){
		    "opt", "bind(\"super+1\", \"true\")\n"
			   "idle({{timeout_ms=5, action=\"lock\"}})\nreturn {cmd = \"good\"}\n"});
		CHECK(shale_lua_reload(&server));
		remove_module("opt");
		if (broken[i] != NULL) {
			write_module((struct module){"opt", broken[i]});
		}
		for (int load = 0; load < 2; load++) {
			CHECK(!shale_lua_reload(&server));
			CHECK(server.config_errors.count == 1);
			CHECK(reported(&server, "init.lua:1: ", "opt"));
			CHECK(shale_bindings_find(&server, "super+1") != NULL);
			CHECK(server.idle.entry_count == 1);
			b = shale_bindings_find(&server, "super+2");
			CHECK(b != NULL && strcmp(b->command_argv[2], "good") == 0);
		}
		teardown_server(&server);
	}

	/* A loop is no broken module: "a" takes the error, and "opt" loads after it. */
	struct shale_server server;
	setup_server(&server);
	write_module((struct module){"a", "pcall(require, \"opt\")\n"});
	write_module((struct module){"opt", "require(\"a\") bind(\"super+1\", \"true\")\n"});
	write_init_lua("require(\"a\") require(\"opt\")\n");
	for (int load = 0; load < 3; load++) {
		CHECK(shale_lua_reload(&server));
		CHECK(shale_bindings_find(&server, "super+1") != NULL);
	}
	/* Now nothing loads it after the loop: the live config stays. */
	write_init_lua("require(\"a\")\n");
	write_module((struct module){"a", "pcall(require, \"opt\")\n"});
	write_module((struct module){"opt", "error(require(\"a\"))\n"});
	CHECK(!shale_lua_reload(&server));
	CHECK(server.config_errors.count == 1);
	CHECK(reported(&server, "a.lua:1: ", "loop"));
	CHECK(shale_bindings_find(&server, "super+1") != NULL);
	teardown_server(&server);
	remove_module("a");
	remove_module("opt");
}

/* A broken file of a dofile in the config folder, or of a require, is reported once, also when a
 * pcall gets the error, and the fallback of the config still runs. */
static void test_error_in_a_pcall_is_reported(void) {
	static const struct {
		const char *text; /* of the file; NULL: there is none */
		const char *init; /* d is dofile, t the path of the file */
		const char *error;
		int errors;
		bool raises; /* init.lua itself ends with the error */
	} rows[] = {
	    {"return 1\n", "assert(pcall(d, t)) fallback()", NULL, 0, false},
	    {NULL, "if not pcall(d, t) then fallback() end", NULL, 0, false},
	    {"not lua\n", "if not pcall(d, t) then fallback() end", "theme.lua:1: ", 1, false},
	    {"\nerror(\"boom\")\n", "if not pcall(d, t) then fallback() end", "theme.lua:2: boom",
	     1, false},
	    {"error({})\n", "if not pcall(d, t) then fallback() end", "theme.lua: ", 1, false},
	    {"error(\"boom\")\n", "if not pcall(function() d(t) end) then fallback() end",
	     "theme.lua:1: boom", 1, false},
	    {"error(\"boom\")\n", "pcall(d, t) fallback() pcall(d, t)", "theme.lua:1: boom", 1,
	     false},
	    {"error(\"boom\")\n", "fallback() d(t)", "theme.lua:1: boom", 1, true},
	    {"error(\"boom\")\n", "require(\"m\").setup() fallback()", "theme.lua:1: boom", 1,
	     false},
	    {"error(\"boom\")\n",
	     "if not pcall(d, t:gsub(\"theme\", \"../out\")) then fallback() end", NULL, 0, false},
	    {NULL, "if not pcall(require, \"theme\") then fallback() end", NULL, 0, false},
	    {"require(\"theme\")\n", "if not pcall(require, \"theme\") then fallback() end", NULL,
	     0, false},
	    {"not lua\n", "if not pcall(require, \"theme\") then fallback() end",
	     "theme.lua:1: ", 1, false},
	    {"error(\"boom\")\n", "if not pcall(require, \"theme\") then fallback() end",
	     "theme.lua:1: boom", 1, false},
	    {"error({})\n", "if not pcall(require, \"theme\") then fallback() end", "theme: ", 1,
	     false},
	    {"error(\"boom\")\n", "pcall(require, \"theme\") fallback() pcall(require, \"theme\")",
	     "theme.lua:1: boom", 1, false},
	    /* An optional module that is missing, passed on by one that exists. */
	    {"local ok, e = pcall(require, \"gone\") error(e)\n",
	     "if not pcall(require, \"theme\") then fallback() end", "'gone' not found", 1, false},
	    /* It fails only on what it got for the broken module. */
	    {"if require(\"bad\").n > 3 then end\n",
	     "if not pcall(require, \"theme\") then fallback() end", "bad.lua:1: bad", 1, false},
	    {"if require(\"bad\").n > 3 then end\n",
	     "require(\"bad\") if not pcall(require, \"theme\") then fallback() end",
	     "bad.lua:1: bad", 1, false},
	    {"error(string.rep(\"x\", 600) .. (n or 1))\n",
	     "pcall(d, t) n = 2 pcall(d, t) fallback()", "xxx2", 2, false},
	    /* Another error whose text holds that of the first one. */
	    {"error(\"\", 0)\n", "pcall(d, t) fallback() error(\"other\")", "init.lua:3: other", 2,
	     true},
	    {"error(\"a\", 0)\n", "pcall(d, t) config(\"no_such.a\", 1) fallback()", "no_such.a", 2,
	     false},
	    {"error(\"bad size \" .. (n or 1))\n", "pcall(d, t) n = 12 pcall(d, t) fallback()",
	     "bad size 12", 2, false},
	    /* The same error with a traceback, and one that is a table. */
	    {"error(\"boom\")\n",
	     "local _, e = xpcall(function() d(t) end, debug.traceback) fallback() error(e, 0)",
	     "theme.lua:1: boom", 1, true},
	    {"error({})\n", "local _, e = pcall(d, t) fallback() error(e)", "theme.lua: ", 1, true},
	    /* The first of two errors comes back. */
	    {"error(\"boom\")\n",
	     "local _, e = pcall(d, t) pcall(require, \"bad\") fallback() error(e)",
	     "theme.lua:1: boom", 2, true},
	};
	remove_module("gone");
	write_module((struct module){"bad", "error(\"bad\")\n"});
	write_module((struct module){"../out", "error(\"boom\")\n"});
	write_module((struct module){"m", "return {setup = function() pcall(dofile, t) end}\n"});
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		remove_module("theme");
		if (rows[i].text != NULL) {
			write_module((struct module){"theme", rows[i].text});
		}
		char text[512];
		snprintf(text, sizeof(text),
			 "d, t = dofile, os.getenv(\"XDG_CONFIG_HOME\") .. \"/shale/theme.lua\"\n"
			 "local function fallback() bind(\"super+1\", \"true\") end\n%s\n",
			 rows[i].init);
		write_init_lua(text);
		for (int startup = 0; startup < 2; startup++) {
			struct shale_server server;
			setup_server(&server);
			if (startup) {
				shale_lua_init(&server);
			} else {
				shale_lua_reload(&server);
			}
			bool ok = server.config_errors.count == rows[i].errors &&
				  (rows[i].error == NULL || reported(&server, "", rows[i].error));
			if (!ok || (shale_bindings_find(&server, "super+1") != NULL) !=
				       (startup || !rows[i].raises)) {
				fprintf(stderr, "FAIL %s %s: %d errors, '%s'\n",
					rows[i].text != NULL ? rows[i].text : "-", rows[i].init,
					server.config_errors.count, server.config_errors.text[0]);
				failures++;
			}
			teardown_server(&server);
		}
	}
	remove_module("../out");
	remove_module("m");
	remove_module("bad");
	remove_module("theme");
}

/* A line may use a name that a later line gives. */
static void test_later_name_is_known(void) {
	static const char *const rows[] = {
	    "config_for(\"later\", \"window_gap\", 5)\nworkspace(\"later\", {\"any\"})",
	    "config_for(\"later\", \"window_gap\", 5)\nmonitor(\"G:H:I\", {name=\"later\"})",
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		write_init_lua(rows[i]);
		if (!shale_lua_reload(&server)) {
			fprintf(stderr, "FAIL %s: %s\n", rows[i], server.config_errors.text[0]);
			failures++;
		}
		teardown_server(&server);
	}
}

/* The outputs keep their live settings, and the store too: a replug must not bring back what the
 * backend refused. */
static void test_refused_outputs_leave_the_store(void) {
	struct shale_server server;
	setup_server(&server);
	struct wlr_output wlr_output = {
	    .name = "DP-1", .make = "D", .model = "E", .serial = "F", .enabled = true};
	struct shale_output output = {.server = &server, .wlr_output = &wlr_output};
	write_init_lua("monitor(\"D:E:F\", {pos={5, 0}})\n");
	CHECK(shale_lua_reload(&server));
	wl_list_insert(&server.outputs, &output.link);

	write_init_lua("monitor(\"D:E:F\", {enabled=false, pos={9, 0}, name=\"new\"})\n"
		       "monitor(\"G:H:I\", {pos={9, 0}})\nbind(\"super+a\", \"true\")\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(server.config_errors.count == 1);
	struct shale_output_config c;
	CHECK(shale_monitor_profile_output_config(&server, &output, &c));
	CHECK(!c.has_enabled && c.has_position && c.x == 5);
	struct shale_monitor_profile_value want = {.field = MON_PROFILE_NAME};
	const struct shale_monitor_profile_value *v =
	    shale_monitor_profile_find(&server, "D:E:F", &want);
	CHECK(v != NULL && strcmp(v->str, "new") == 0);
	want.field = MON_PROFILE_POS;
	v = shale_monitor_profile_find(&server, "G:H:I", &want);
	CHECK(v != NULL && v->x == 9);
	CHECK(shale_bindings_find(&server, "super+a") != NULL);

	wl_list_remove(&output.link);
	teardown_server(&server);
}

/* A monitor that is connected as D:E:F and named "desk". */
struct fake_monitor {
	struct wlr_output wlr_output;
	struct shale_output output;
	struct shale_monitor monitor;
};

static void connect_monitor(struct shale_server *server, struct fake_monitor *fake, char *serial) {
	*fake = (struct fake_monitor){
	    .wlr_output =
		{.name = "DP-1", .make = "D", .model = "E", .serial = serial, .enabled = true},
	    .output = {.server = server, .wlr_output = &fake->wlr_output},
	    .monitor = {.server = server,
			.id = 1,
			.name = "desk",
			.identity = "D:E:F",
			.output = &fake->output},
	};
	fake->output.monitor = &fake->monitor;
	wl_list_insert(&server->outputs, &fake->output.link);
	know_monitor(server, &fake->monitor);
}

static void disconnect_monitor(struct shale_server *server, struct fake_monitor *fake) {
	wl_list_remove(&fake->output.link);
	forget_monitors(server);
}

/* The file gives the monitor a new name (the longest), and a line still uses the old one. */
static void test_config_for_the_old_monitor_name(void) {
	struct shale_server server;
	setup_server(&server);
	struct fake_monitor fake;
	connect_monitor(&server, &fake, "F");
	write_init_lua("monitor(\"D:E:F\", {name=(\"m\"):rep(127)})\n"
		       "config_for((\"m\"):rep(127), \"border_width\", 6)\n"
		       "config_for(\"desk\", \"window_gap\", 5)\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(server.config_errors.count == 1);
	CHECK(reported(&server, "init.lua:3: ", "config_for('desk', ...): no such monitor"));
	CHECK(strlen(fake.monitor.name) == 127);
	CHECK(strcmp(shale_config_get_for_monitor(&server, &fake.monitor, "border_width"), "6") ==
	      0);
	CHECK(shale_config_get(&server, "desktop:desk:window_gap") == NULL);
	disconnect_monitor(&server, &fake);
	teardown_server(&server);
}

/* shale-58u: a scope that means nothing after the load is one error, with its line. */
static void test_config_for_a_stale_scope(void) {
	static const struct {
		const char *init, *where, *error;
		bool parked;
	} rows[] = {
	    {"monitor(\"D:E:F\", {name=\"new\"})\nconfig_for(\"desk\", \"window_gap\", \"bad\")\n",
	     "init.lua:2: ", "window_gap", false},
	    /* a workspace that the file does not have any more */
	    {"workspace(\"b\", {\"any\"})\n\nconfig_for(\"1\", \"window_gap\", 5)\n",
	     "init.lua:3: ", "config_for('1', ...): no such monitor or workspace", false},
	    {"monitor(\"D:E:F\", {name=\"new\"})\nconfig_for(\"desk\", \"window_gap\", 5)\n",
	     "init.lua:2: ", "config_for('desk', ...): no such monitor", true},
	    {"monitor(\"D:E:F\", {name=\"a\"})\nmonitor(\"D:E:F\", {name=\"new\"})\n"
	     "config_for(\"a\", \"window_gap\", 5)\n",
	     "init.lua:3: ", "config_for('a', ...): no such monitor", false},
	    /* the module fails, so the name that it set does not count */
	    {"monitor(\"D:E:F\", {name=\"new\"})\nrequire(\"stale\")\n"
	     "config_for(\"new\", \"window_gap\", 5)\n",
	     "stale.lua:2: ", "boom", false},
	};
	write_module(
	    (struct module){"stale", "monitor(\"D:E:F\", {name=\"a\"})\nerror(\"boom\")\n"});
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		struct fake_monitor fake;
		connect_monitor(&server, &fake, "F");
		write_init_lua("config_for(\"desk\", \"window_gap\", 5)\n");
		CHECK(shale_lua_reload(&server));
		if (rows[i].parked) {
			fake.output.monitor = NULL;
			fake.monitor.output = NULL;
			snprintf(fake.monitor.identity, sizeof(fake.monitor.identity), "D:E:F");
		}
		write_init_lua(rows[i].init);
		CHECK(!shale_lua_reload(&server));
		if (server.config_errors.count != 1 ||
		    !reported(&server, rows[i].where, rows[i].error)) {
			fprintf(stderr, "FAIL row %zu: %d errors, '%s' '%s'\n", i,
				server.config_errors.count, server.config_errors.text[0],
				server.config_errors.text[1]);
			failures++;
		}
		disconnect_monitor(&server, &fake);
		teardown_server(&server);
	}
}

/* A config folder with a long path loads, and so does a module with a long name, also as last
 * good text. */
static void test_long_config_path(void) {
	char path[1200];
	int len = snprintf(path, sizeof(path), "%s", tmpdir);
	while (len < 1000) {
		len += snprintf(path + len, sizeof(path) - (size_t)len, "/.");
	}
	setenv("XDG_CONFIG_HOME", path, 1);
	char name[201] = {0};
	memset(name, 'm', sizeof(name) - 1);
	struct shale_server server;
	setup_server(&server);
	write_module(
	    (struct module){name, "bind(\"super+1\", \"true\") if n then error(\"boom\") end\n"});
	write_init_lua("require((\"m\"):rep(200))\nbind(\"super+2\", \"true\")\n");
	shale_lua_init(&server);
	CHECK(server.config_errors.count == 0);
	CHECK(shale_bindings_find(&server, "super+1") != NULL);
	write_module((struct module){name, "this is not lua\n"});
	CHECK(!shale_lua_reload(&server));
	CHECK(reported(&server, "error loading module 'mmm", "m.lua:1: '=' expected"));
	CHECK(shale_bindings_find(&server, "super+1") != NULL);
	CHECK(shale_bindings_find(&server, "super+2") != NULL);
	write_init_lua("n = 1 require((\"m\"):rep(200))\n"); /* an error in the last good text */
	CHECK(!shale_lua_reload(&server));
	CHECK(reported(&server, "", "boom") && reported(&server, "", "mmm.lua (last good"));
	teardown_server(&server);
	setenv("XDG_CONFIG_HOME", tmpdir, 1);
}

/* Both modules break and the outer one raises after it loaded the inner one: the text that worked
 * serves every reload until the files are good again. */
static void test_last_good_text_survives_failed_reloads(void) {
	struct shale_server server;
	setup_server(&server);
	write_module((struct module){"inner", "bind(\"super+1\", \"true\")\n"});
	write_module((struct module){"outer", "require(\"inner\") bind(\"super+2\", \"true\")\n"});
	write_init_lua("require(\"outer\")\n");
	REQUIRE(shale_lua_reload(&server));
	write_module((struct module){"inner", "this is not lua\n"});
	write_module((struct module){"outer", "require(\"inner\") error(\"boom\")\n"});
	for (int i = 0; i < 4; i++) {
		CHECK(!shale_lua_reload(&server));
		CHECK(server.config_errors.count == 2);
		CHECK(shale_bindings_find(&server, "super+1") != NULL);
		CHECK(shale_bindings_find(&server, "super+2") != NULL);
	}
	teardown_server(&server);
}

/* At startup a module may be one function. */
static void test_error_in_a_module_function(void) {
	struct shale_server server;
	setup_server(&server);
	write_module((struct module){"inner",
				     "return function(n) bind(\"super+\" .. n, \"true\") "
				     "if n == 2 then error(\"boom\") end return n + 1 end\n"});
	write_init_lua(
	    "local n = require(\"inner\")(1)\nrequire(\"inner\")(n)\n"
	    "if not pcall(require(\"inner\"), n) then bind(\"super+3\", \"true\") end\n");
	shale_lua_init(&server);
	CHECK(server.config_errors.count == 1);
	CHECK(reported(&server, "init.lua:2: ", "inner.lua:1: boom"));
	CHECK(shale_bindings_find(&server, "super+1") != NULL);
	CHECK(shale_bindings_find(&server, "super+2") != NULL);
	CHECK(shale_bindings_find(&server, "super+3") != NULL);
	teardown_server(&server);
}

static uint32_t random_state;

static uint32_t random_below(uint32_t n) { /* xorshift32: the same files in every run */
	random_state ^= random_state << 13;
	random_state ^= random_state >> 17;
	random_state ^= random_state << 5;
	return random_state % n;
}

#define RANDOM_MODULES 5

/* Writes a file of random good items, refused items, nested requires and errors. */
static void write_random_module(const char *name, bool init) {
	static const char *const items[] = {
	    "bind(\"super+%u\", \"true\")",
	    "bind(\"super+%u\", string.rep(\"x\", 600))",
	    "bind(\"super+%u\", \"true\", {repeat_delay_ms=\"x\"})",
	    "rule(\"r%u\", {corner=%u})",
	    "rule(\"r%u\", {desktop=string.rep(\"x\", 600)})",
	    "rule(\"r%u\", {opacity={}})",
	    "config(\"window_gap\", %u)",
	    "config(\"border_width\", \"x%u\")",
	    "config_for(\"A:B:%u\", \"border_width\", %u)",
	    "config_for(\"A:B:%u\", \"border_width\", \"x\")",
	    "monitor(\"A:B:%u\", {pos={%u, 0}})",
	    "monitor(\"A:B:%u\", {pos={\"x\"}, scale=99})",
	    "profile(\"p%u\", {open={duration_ms=%u}})",
	    "profile(\"p%u\", {open={duration_ms=\"x\"}, close=5})",
	    "workspace(\"w%u\", {\"o%u\"}, each(\"external\"))",
	    "workspace(\"w%u\", {\"o%u\", \"any\"})",
	    "workspace(\"w%u\", {\"o1\"}, 5)",
	    "workspace(\"w%u\", {5})",
	    "idle({{timeout_ms=%u, action=\"dim\"}})",
	    "idle({{timeout_ms=\"x%u\"}})",
	    "autostart({\"true\", {}}) -- %u",
	    "idle(require(\"m%u\"))",
	    "rule(\"r%u\", require(\"m%u\"))",
	    "require(\"m%u\")",
	    "require(\"m%u\")",
	    "require(\"m%u\").f()",
	    "pcall(require, \"m%u\")",
	};
	char *text = NULL;
	size_t size = 0;
	FILE *f = open_memstream(&text, &size);
	uint32_t count = random_below(12);
	for (uint32_t i = 0; i < count; i++) {
		const char *item = items[random_below(sizeof(items) / sizeof(items[0]))];
		/* One unused argument is fine for the items with one %u. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
		fprintf(f, item, random_below(RANDOM_MODULES), random_below(9));
#pragma GCC diagnostic pop
		fputc('\n', f);
	}
	uint32_t end = random_below(init ? 12 : 6);
	if (end == 0) {
		fputs("error(\"boom\")\n", f);
	} else if (end == 1) {
		fputs("this is not lua\n", f);
	} else if (!init) {
		fputs("return {f = function() end}\n", f);
	}
	fclose(f);
	write_module((struct module){name, text});
	free(text);
}

/* What a reload may change, as text. */
static char *live_config(struct shale_server *server) {
	char *text = NULL;
	size_t size = 0;
	FILE *f = open_memstream(&text, &size);
	char *binds = shale_bindings_list(server);
	fprintf(f, "%s\ngap %s border %s\n", binds, shale_config_get(server, "window_gap"),
		shale_config_get(server, "border_width"));
	free(binds);
	struct shale_rule *r;
	wl_list_for_each(r, &server->rules.rules, link) {
		fprintf(f, "rule %s %s\n", r->pattern, r->options);
	}
	for (int i = 0; i < server->idle.entry_count; i++) {
		fprintf(f, "idle %u\n", server->idle.entries[i].timeout_ms);
	}
	for (int i = 0; i < RANDOM_MODULES; i++) {
		char name[32];
		snprintf(name, sizeof(name), "p%d", i);
		struct shale_anim_profile_def def;
		if (shale_anim_profile_store_get(server, name, &def)) {
			fprintf(f, "%s %u\n", name, def.open.duration_ms);
		}
		snprintf(name, sizeof(name), "A:B:%d", i);
		struct shale_monitor_profile_value want = {.field = MON_PROFILE_POS};
		const struct shale_monitor_profile_value *v =
		    shale_monitor_profile_find(server, name, &want);
		fprintf(f, "%s %d", name, v ? v->x : -1);
		want.field = MON_PROFILE_CONFIG;
		snprintf(want.key, sizeof(want.key), "border_width");
		v = shale_monitor_profile_find(server, name, &want);
		fprintf(f, " %s\n", v ? v->value : "-");
	}
	fprintf(f, "lines %s\n", live_lines(server));
	fclose(f);
	return text;
}

/* Random mixes of refused items, nested requires and raises. The sanitizers watch the memory; here
 * a second reload of the same files must change nothing and report the same. */
static void test_random_reloads(void) {
	for (uint32_t run = 1; run <= 151; run++) {
		uint32_t seed = run <= 150 ? run : 752; /* 752: a bind only in a refused module */
		random_state = seed * 2654435761U;
		struct shale_server server;
		setup_server(&server);
		for (int load = 0; load < 6; load++) {
			for (int i = 0; i < RANDOM_MODULES; i++) {
				char name[8];
				snprintf(name, sizeof(name), "m%d", i);
				if (random_below(8) == 0) {
					remove_module(name);
				} else {
					write_random_module(name, false);
				}
			}
			write_random_module("init", true);
			if (load == 0) {
				shale_lua_init(&server);
				server.autostart_ran = true;
				continue;
			}
			shale_lua_reload(&server);
			int errors = server.config_errors.count;
			char *first = live_config(&server);
			shale_lua_reload(&server);
			char *second = live_config(&server);
			if (strcmp(first, second) != 0 || errors != server.config_errors.count) {
				fprintf(stderr, "FAIL seed %u load %d: %d and %d errors\n%s---\n%s",
					seed, load, errors, server.config_errors.count, first,
					second);
				failures++;
			}
			free(first);
			free(second);
		}
		teardown_server(&server);
	}
	for (int i = 0; i < RANDOM_MODULES; i++) {
		char name[8];
		snprintf(name, sizeof(name), "m%d", i);
		remove_module(name);
	}
}

/* A reload applies differences. After any change of the file the config is the one of a new start.
 */
static void test_reload_ends_as_a_start(void) {
	static const char *const items[] = {
	    "bind(\"super+%u\", \"echo %u\")\n",
	    "bind(\"super+%u\", \"true\", {repeat_delay_ms=%u})\n",
	    "rule(\"r%u\", {corner=%u, opacity=0.5, state=\"tiled\"})\n",
	    "config(\"window_gap\", %u + %u)\n",
	    "config(\"border_width\", %u + %u)\n",
	    "config_for(\"A:B:%u\", \"border_width\", %u)\n",
	    "monitor(\"A:B:%u\", {pos={%u, 0}})\n",
	    "profile(\"p%u\", {open={duration_ms=%u}})\n",
	    "workspace(\"w%u\", {\"o%u\", \"any\"}, {\"o4\"})\n",
	    "idle({{timeout_ms=%u + %u, action=\"dim\"}})\n",
	};
	random_state = 2654435761U;
	struct shale_server server;
	setup_server(&server);
	int compared = 0;
	for (int load = 0; load < 400; load++) {
		char text[2048] = "bind(\"super+x\", \"true\")\n";
		for (uint32_t i = random_below(10); i > 0; i--) {
			size_t used = strlen(text);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
			snprintf(text + used, sizeof(text) - used,
				 items[random_below(sizeof(items) / sizeof(items[0]))],
				 random_below(RANDOM_MODULES), random_below(4));
#pragma GCC diagnostic pop
		}
		write_init_lua(text);
		if (!shale_lua_reload(&server)) {
			continue; /* a workspace twice: the live one stays */
		}
		struct shale_server fresh;
		setup_server(&fresh);
		shale_lua_init(&fresh);
		char *want = live_config(&fresh);
		char *got = live_config(&server);
		if (strcmp(want, got) != 0) {
			fprintf(stderr, "FAIL load %d:\n%s--- want\n%s--- got\n%s", load, text,
				want, got);
			failures++;
		}
		compared++;
		free(want);
		free(got);
		teardown_server(&fresh);
	}
	CHECK(compared > 200);
	teardown_server(&server);
}

/* A refused output commit costs the output settings only: all else is as without the monitor()
 * call, at startup and in a reload. */
static void test_refused_outputs_change_nothing_else(void) {
	static const char good[] =
	    "bind(\"super+1\", \"true\")\nrule(\"r1\", {opacity=0.5})\n"
	    "config{window_gap=7, border_width=4}\nmonitor(\"A:B:1\", {pos={8, 0}})\n"
	    "config_for(\"A:B:1\", \"border_width\", 6)\nprofile(\"p1\", {open={duration_ms=9}})\n"
	    "workspace(\"w1\", {\"D:E:F\", \"any\"})\n"
	    "idle({{timeout_ms=5, action=\"dim\"}})\n";
	char refused[1024];
	snprintf(refused, sizeof(refused),
		 "monitor(\"D:E:F\", {enabled=false, pos={9, 0}, scale=2})\n%s", good);
	for (int reload = 0; reload < 2; reload++) {
		struct shale_server server;
		setup_server(&server);
		struct fake_monitor fake;
		connect_monitor(&server, &fake, "F");
		write_init_lua(good);
		REQUIRE(shale_lua_reload(&server));
		char *want = live_config(&server);
		if (reload == 0) {
			disconnect_monitor(&server, &fake);
			teardown_server(&server);
			setup_server(&server);
			connect_monitor(&server, &fake, "F");
		}
		write_init_lua(refused);
		if (reload == 0) {
			shale_lua_init(&server);
		} else {
			shale_lua_reload(&server);
		}
		CHECK(server.config_errors.count == 1);
		CHECK(reported(&server, "monitor(): ", "last enabled output"));
		char *got = live_config(&server);
		CHECK(strcmp(want, got) == 0);
		struct shale_output_config c;
		shale_monitor_profile_output_config(&server, &fake.output, &c);
		CHECK(!c.has_enabled && !c.has_position && !c.has_scale);
		CHECK(fake.wlr_output.enabled && strcmp(fake.monitor.name, "desk") == 0);
		free(want);
		free(got);
		disconnect_monitor(&server, &fake);
		teardown_server(&server);
	}
}

/* The only bind() is bad: a reload adds the built-in binds, as a startup does. */
static void test_reload_without_a_bind_adds_builtin(void) {
	struct shale_server server;
	setup_server(&server);
	write_init_lua("bind(\"super+a\", \"true\")\n");
	REQUIRE(shale_lua_reload(&server));
	write_init_lua("bind(\"super+NotAKey\", \"true\")\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(shale_bindings_find(&server, "super+a") == NULL);
	CHECK(shale_bindings_find(&server, "super+Return") != NULL);

	/* A refused bind on built-in keys does not keep that one bind in place of all of them. */
	write_init_lua("bind(\"super+h\", string.rep(\"x\", 600))\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(shale_bindings_find(&server, "super+Return") != NULL);

	/* A bind set over IPC stays when the built-in config has the same keys. */
	char *argv[] = {"mine"};
	char err[128];
	CHECK(shale_bindings_add(&server, "super+h", argv, 1, err, sizeof(err)));
	CHECK(!shale_lua_reload(&server));
	struct shale_binding *b = shale_bindings_find(&server, "super+h");
	CHECK(b != NULL && !b->from_lua && strcmp(b->command_argv[0], "mine") == 0);
	b = shale_bindings_find(&server, "super+j");
	CHECK(b != NULL && b->from_lua);

	/* The single key would fire before the chain of the IPC bind can start. */
	CHECK(shale_bindings_add(&server, "Super+J;x", argv, 1, err, sizeof(err)));
	CHECK(!shale_lua_reload(&server));
	CHECK(shale_bindings_find(&server, "super+j") == NULL);
	CHECK(shale_bindings_find(&server, "Super+J;x") != NULL);
	CHECK(shale_bindings_find(&server, "super+k") != NULL);
	teardown_server(&server);
}

static void test_error_list_is_capped(void) {
	struct shale_server server;
	setup_server(&server);
	write_init_lua("for i = 1, 40 do config(\"no_such.\" .. i, 1) end\n"
		       "bind(\"super+a\", \"true\")\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(server.config_errors.count == 40);
	CHECK(strstr(server.config_errors.text[0], "no_such.1'") != NULL);
	CHECK(strstr(server.config_errors.text[SHALE_MAX_CONFIG_ERRORS - 1], "no_such.32'") !=
	      NULL);
	CHECK(shale_bindings_find(&server, "super+a") != NULL);
	write_init_lua("bind(\"super+a\", \"true\")\n");
	CHECK(shale_lua_reload(&server));
	CHECK(server.config_errors.count == 0);
	teardown_server(&server);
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
	CHECK(server.config_errors.count == 0);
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
	test_config_for_unknown_scope_is_skipped();
	test_missing_init_lua_is_not_an_error();
	test_startup_default_registers_binds();
	test_workspace_lines();
	test_reload_keeps_skipped_workspace();
	test_unknown_screen_is_a_warning();
	test_monitor_output_fields_validate();
	test_monitor_output_fields_stored();
	test_long_monitor_identity_matches_itself();
	test_docs_example_loads_with_monitor_absent();
	test_docs_example_loads_with_monitor_present();
	test_startup_keeps_what_loaded();
	test_config_schema_rejects_bad_values();
	test_over_limit_values_rejected();
	test_pcall_over_limit_stages_nothing();
	test_bad_item_is_skipped();
	test_live_items_stay();
	test_owner_config_survives_each_broken_module();
	test_pcall_sees_an_error_in_setup();
	test_failed_module_is_skipped();
	test_skipped_rule_outlives_the_outer_module();
	test_stand_in_of_a_failed_module();
	test_pcall_require_keeps_what_worked();
	test_error_in_a_pcall_is_reported();
	test_later_name_is_known();
	test_refused_outputs_leave_the_store();
	test_config_for_the_old_monitor_name();
	test_config_for_a_stale_scope();
	test_long_config_path();
	test_last_good_text_survives_failed_reloads();
	test_error_in_a_module_function();
	test_refused_outputs_change_nothing_else();
	test_reload_without_a_bind_adds_builtin();
	test_random_reloads();
	test_reload_ends_as_a_start();
	test_error_list_is_capped();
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
