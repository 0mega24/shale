// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ipc/ipc.h"
#include "shale.h"

/* profile() of init.lua: no client can see what a profile holds. The rest of the config is in
 * test/contract/config_file.py. */
static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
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
	shale_lua_finish(server);
	shale_bindings_finish(server);
	shale_idle_finish(server);
	shale_rule_remove_all(server);
	shale_monitor_profile_store_clear(server);
	shale_anim_profile_store_finish(server);
	shale_config_finish(server);
	wl_display_destroy(server->wl_display);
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

	/* A bad field and a refused call keep what they had. */
	write_init_lua("profile(\"default\", {close={duration_ms=\"x\"}, open={duration_ms=9}})\n"
		       "profile(\"p\", 5)\n");
	CHECK(!shale_lua_reload(&server));
	CHECK(profile_def(&server, "default").open.duration_ms == 9);
	CHECK(profile_def(&server, "default").close.duration_ms == 50);
	CHECK(profile_def(&server, "p").close.duration_ms == 51);
	teardown_server(&server);
}

int main(void) {
	make_tmpdir();

	test_profile_extends_each_builtin();
	test_profile_startup_reload_lifecycle();

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_lua_config: all tests passed\n");
	return 0;
}
