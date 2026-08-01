#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "shale.h"

static int failures = 0;

#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,          \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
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

static void remove_init_lua(void) {
	char path[512];
	snprintf(path, sizeof(path), "%s/shale/init.lua", tmpdir);
	unlink(path);
}

static void setup_server(struct shale_server *server) {
	memset(server, 0, sizeof(*server));
	wl_list_init(&server->children);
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
	shale_idle_init(server);
}

static void teardown_server(struct shale_server *server) {
	shale_child_reap(server);
	shale_bindings_finish(server);
	wl_display_destroy(server->wl_display);
}

static int rule_count(struct shale_server *server) {
	int n = 0;
	struct shale_rule *r;
	wl_list_for_each(r, &server->rules.rules, link) { n++; }
	return n;
}

static void test_bind_rule_config_staged_and_applied(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua(
	    "bind(\"super+Return\", \"true\")\n"
	    "rule(\"Alacritty\", {state=\"floating\", opacity=\"0.9\"})\n"
	    "config(\"border_width\", \"9\")\n"
	    "config{window_gap = 12, split_ratio = 0.4}\n");

	CHECK(shale_lua_reload(&server));

	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+Return") != NULL);
	free(list);

	CHECK(rule_count(&server) == 1);
	struct shale_rule *r =
	    wl_container_of(server.rules.rules.next, r, link);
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
	CHECK(
	    shale_bindings_add(&server, "super+z", argv, 1, err, sizeof(err)));

	write_init_lua(
	    "bind(\"super+a\", \"true\")\nbind(\"super+b\", \"true\")\n");
	CHECK(shale_lua_reload(&server));

	char *list = shale_bindings_list(&server);
	CHECK(list != NULL);
	CHECK(strstr(list, "super+z") != NULL);
	CHECK(strstr(list, "super+a") != NULL);
	CHECK(strstr(list, "super+b") != NULL);
	free(list);

	write_init_lua("bind(\"super+a\", \"true\")\n");
	CHECK(shale_lua_reload(&server));

	list = shale_bindings_list(&server);
	CHECK(list != NULL);
	CHECK(strstr(list, "super+z") != NULL); /* shalec-owned bind survives */
	CHECK(strstr(list, "super+a") != NULL);
	CHECK(strstr(list, "super+b") ==
	      NULL); /* dropped from init.lua, so cleared */
	free(list);

	teardown_server(&server);
}

static void test_syntax_error_rejects_atomically(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua("bind(\"super+a\", \"true\")\n");
	CHECK(shale_lua_reload(&server));
	char *before = shale_bindings_list(&server);
	CHECK(before != NULL);

	write_init_lua("bind(\"super+a\" -- unbalanced paren, syntax error\n");
	CHECK(!shale_lua_reload(&server));

	char *after = shale_bindings_list(&server);
	CHECK(after != NULL);
	CHECK(strcmp(before, after) == 0);

	free(before);
	free(after);
	teardown_server(&server);
}

static void test_runtime_error_rejects_atomically(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua(
	    "bind(\"super+a\", \"true\")\nconfig(\"border_width\", \"3\")\n");
	CHECK(shale_lua_reload(&server));
	const char *before = shale_config_get(&server, "border_width");
	CHECK(strcmp(before, "3") == 0);

	/* second bind stages fine, then a runtime error aborts the whole
	 * script -- nothing from this candidate should apply, including the
	 * config() call that ran before the error. */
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

static void test_config_for_unknown_scope_rejects_whole_reload(void) {
	struct shale_server server;
	setup_server(&server);

	write_init_lua(
	    "bind(\"super+d\", \"true\")\n"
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

int main(void) {
	make_tmpdir();

	test_bind_rule_config_staged_and_applied();
	test_reload_clears_removed_binds_preserves_shalec();
	test_syntax_error_rejects_atomically();
	test_runtime_error_rejects_atomically();
	test_config_for_unknown_scope_rejects_whole_reload();
	test_missing_init_lua_is_not_an_error();
	test_startup_default_registers_binds();

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_lua_config: all tests passed\n");
	return 0;
}
