// SPDX-License-Identifier: BSD-2-Clause
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wlr/types/wlr_keyboard.h>
#include <xkbcommon/xkbcommon.h>

#include "shale.h"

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
	snprintf(tmpdir, sizeof(tmpdir), "/tmp/shale-bindings-test-XXXXXX");
	if (mkdtemp(tmpdir) == NULL) {
		fprintf(stderr, "mkdtemp failed\n");
		exit(1);
	}
}

static bool wait_for_marker(const char *name, int timeout_ms) {
	char path[512];
	snprintf(path, sizeof(path), "%s/%s", tmpdir, name);
	int waited = 0;
	while (waited < timeout_ms) {
		if (access(path, F_OK) == 0) {
			return true;
		}
		usleep(10000);
		waited += 10;
	}
	return false;
}

static void touch_argv(char **argv, const char *marker) {
	static char script[512];
	snprintf(script, sizeof(script), "touch %s/%s", tmpdir, marker);
	argv[0] = "sh";
	argv[1] = "-c";
	argv[2] = script;
	argv[3] = NULL;
}

static void append_argv(char **argv, const char *marker) {
	static char script[512];
	snprintf(script, sizeof(script), "printf x >> %s/%s", tmpdir, marker);
	argv[0] = "sh";
	argv[1] = "-c";
	argv[2] = script;
	argv[3] = NULL;
}

static void setup_server(struct shale_server *server) {
	memset(server, 0, sizeof(*server));
	server->wl_display = wl_display_create();
	shale_config_init(server);
	shale_bindings_init(server);
}

static void teardown_server(struct shale_server *server) {
	shale_child_terminate_all(&server->children);
	shale_bindings_finish(server);
	shale_config_finish(server);
	wl_display_destroy(server->wl_display);
}

static void test_combo_parse_forms(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];

	static const struct {
		const char *combo;
		bool valid;
	} cases[] = {
	    {"super+shift+q", true}, {"super+w:h", true},    {"super+apostrophe;r", true},
	    {"~super+space", true},  {"super+@space", true}, {"mod1+ctrl+lock+a", true},
	    {"super+", false},	     {"notamod+q", false},   {"super+not_a_real_keysym_xyz", false},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		touch_argv(argv, "combo");
		bool ok = shale_bindings_add(&server, cases[i].combo, argv, 3, err, sizeof(err));
		if (ok != cases[i].valid) {
			fprintf(stderr, "FAIL combo \"%s\" expected %s\n", cases[i].combo,
				cases[i].valid ? "accept" : "reject");
			failures++;
		}
	}

	teardown_server(&server);
}

static void test_list_and_remove(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];

	touch_argv(argv, "m1");
	CHECK(shale_bindings_add(&server, "super+q", argv, 3, err, sizeof(err)));

	char *list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+q") != NULL);
	free(list);

	CHECK(shale_bindings_remove(&server, "super+q"));
	CHECK(!shale_bindings_remove(&server, "super+q"));

	list = shale_bindings_list(&server);
	CHECK(list != NULL && strstr(list, "super+q") == NULL);
	free(list);

	teardown_server(&server);
}

static void test_single_chord_fires(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	touch_argv(argv, "single");
	CHECK(shale_bindings_add(&server, "super+q", argv, 3, err, sizeof(err)));

	bool replay = true;
	bool handled = shale_bindings_handle_key(
	    &server, WLR_MODIFIER_LOGO, xkb_keysym_from_name("q", XKB_KEYSYM_CASE_INSENSITIVE),
	    false, &replay);
	CHECK(handled);
	CHECK(!replay);
	CHECK(wait_for_marker("single", 1000));
	CHECK(server.binds.depth == 0);

	teardown_server(&server);
}

static void test_lock_modifiers_ignored(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	touch_argv(argv, "locked_mods");
	CHECK(shale_bindings_add(&server, "super+q", argv, 3, err, sizeof(err)));

	bool replay = true;
	bool handled = shale_bindings_handle_key(
	    &server, WLR_MODIFIER_LOGO | WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2,
	    xkb_keysym_from_name("q", XKB_KEYSYM_CASE_INSENSITIVE), false, &replay);
	CHECK(handled);
	CHECK(!replay);
	CHECK(wait_for_marker("locked_mods", 1000));
	CHECK(server.binds.depth == 0);

	teardown_server(&server);
}

/* src/input/input.c must look up level 0 (unshifted), not xkb_state_key_get_syms, or
 * "shift + h" never matches physical h+Shift. */
static void test_shift_level0_keysym_stable(void) {
	struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_rule_names names = {0};
	struct xkb_keymap *keymap =
	    xkb_keymap_new_from_names(ctx, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
	CHECK(keymap != NULL);
	if (keymap == NULL) {
		xkb_context_unref(ctx);
		return;
	}

	xkb_keycode_t h_keycode = XKB_KEYCODE_INVALID;
	for (xkb_keycode_t kc = 8; kc < 256 && h_keycode == XKB_KEYCODE_INVALID; kc++) {
		const xkb_keysym_t *syms;
		int n = xkb_keymap_key_get_syms_by_level(keymap, kc, 0, 0, &syms);
		if (n == 1 && syms[0] == XKB_KEY_h) {
			h_keycode = kc;
		}
	}
	CHECK(h_keycode != XKB_KEYCODE_INVALID);

	struct xkb_state *state = xkb_state_new(keymap);
	xkb_mod_index_t shift_idx = xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_SHIFT);
	xkb_state_update_mask(state, 1 << shift_idx, 0, 0, 0, 0, 0);

	const xkb_keysym_t *syms;
	int n = xkb_state_key_get_syms(state, h_keycode, &syms);
	CHECK(n == 1 && syms[0] == XKB_KEY_H);

	xkb_layout_index_t layout = xkb_state_key_get_layout(state, h_keycode);
	n = xkb_keymap_key_get_syms_by_level(keymap, h_keycode, layout, 0, &syms);
	CHECK(n == 1 && syms[0] == XKB_KEY_h);

	xkb_state_unref(state);
	xkb_keymap_unref(keymap);
	xkb_context_unref(ctx);
}

static void test_unrelated_key_not_handled(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	touch_argv(argv, "unused");
	CHECK(shale_bindings_add(&server, "super+q", argv, 3, err, sizeof(err)));

	bool replay = false;
	bool handled = shale_bindings_handle_key(
	    &server, 0, xkb_keysym_from_name("z", XKB_KEYSYM_CASE_INSENSITIVE), false, &replay);
	CHECK(!handled);

	teardown_server(&server);
}

static void test_one_shot_chain(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	touch_argv(argv, "chain");
	CHECK(shale_bindings_add(&server, "super+w;h", argv, 3, err, sizeof(err)));

	bool replay = false;
	xkb_keysym_t w = xkb_keysym_from_name("w", XKB_KEYSYM_CASE_INSENSITIVE);
	xkb_keysym_t h = xkb_keysym_from_name("h", XKB_KEYSYM_CASE_INSENSITIVE);

	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, w, false, &replay));
	CHECK(server.binds.depth == 1);
	CHECK(!wait_for_marker("chain", 100));

	/* Physical input releases the prefix key and modifier before the plain
	 * second chord. Those releases must leave the pending chain intact. */
	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, w, true, &replay));
	CHECK(shale_bindings_handle_key(&server, 0, XKB_KEY_Super_L, true, &replay));
	/* So must a modifier, which the window gets as without a chain. */
	const xkb_keysym_t modifiers[] = {
	    XKB_KEY_Shift_R,	      XKB_KEY_Control_L,  XKB_KEY_Alt_L,
	    XKB_KEY_Super_L,	      XKB_KEY_Caps_Lock,  XKB_KEY_Num_Lock,
	    XKB_KEY_ISO_Level3_Shift, XKB_KEY_Mode_switch};
	for (size_t i = 0; i < sizeof(modifiers) / sizeof(modifiers[0]); i++) {
		CHECK(!shale_bindings_handle_key(&server, 0, modifiers[i], false, &replay));
	}
	CHECK(server.binds.depth == 1);

	CHECK(shale_bindings_handle_key(&server, 0, h, false, &replay));
	CHECK(wait_for_marker("chain", 1000));
	CHECK(server.binds.depth == 0);
	CHECK(server.binds.table_depth == -1);

	/* 'h' alone (no prior super+w) must not match now that the chain reset
	 */
	bool handled = shale_bindings_handle_key(&server, 0, h, false, &replay);
	CHECK(!handled);

	teardown_server(&server);
}

static void test_one_shot_chain_abort_and_retry(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	touch_argv(argv, "chain2");
	CHECK(shale_bindings_add(&server, "super+w;h", argv, 3, err, sizeof(err)));
	touch_argv(argv, "solo");
	CHECK(shale_bindings_add(&server, "z", argv, 3, err, sizeof(err)));

	bool replay = false;
	xkb_keysym_t w = xkb_keysym_from_name("w", XKB_KEYSYM_CASE_INSENSITIVE);
	xkb_keysym_t z = xkb_keysym_from_name("z", XKB_KEYSYM_CASE_INSENSITIVE);

	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, w, false, &replay));
	CHECK(server.binds.depth == 1);

	/* stray key that doesn't continue the chain: abort, then retry as a
	 * fresh match (fires the unrelated "z" binding). */
	CHECK(shale_bindings_handle_key(&server, 0, z, false, &replay));
	CHECK(wait_for_marker("solo", 1000));
	CHECK(!wait_for_marker("chain2", 100));
	CHECK(server.binds.depth == 0);

	teardown_server(&server);
}

static void test_locked_chain(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	touch_argv(argv, "locked_h");
	CHECK(shale_bindings_add(&server, "super+r:h", argv, 3, err, sizeof(err)));
	touch_argv(argv, "locked_j");
	CHECK(shale_bindings_add(&server, "super+r:j", argv, 3, err, sizeof(err)));
	touch_argv(argv, "locked_deep");
	CHECK(shale_bindings_add(&server, "super+r:k;j", argv, 3, err, sizeof(err)));

	bool replay = false;
	xkb_keysym_t r = xkb_keysym_from_name("r", XKB_KEYSYM_CASE_INSENSITIVE);
	xkb_keysym_t h = xkb_keysym_from_name("h", XKB_KEYSYM_CASE_INSENSITIVE);
	xkb_keysym_t j = xkb_keysym_from_name("j", XKB_KEYSYM_CASE_INSENSITIVE);
	xkb_keysym_t escape = XKB_KEY_Escape;

	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, r, false, &replay));
	CHECK(shale_bindings_handle_key(&server, 0, h, false, &replay));
	CHECK(wait_for_marker("locked_h", 1000));
	CHECK(server.binds.table_depth >= 0);

	CHECK(shale_bindings_handle_key(&server, 0, j, false, &replay));
	CHECK(wait_for_marker("locked_j", 1000));
	CHECK(server.binds.table_depth >= 0);

	/* a key of none of them is for no window, and a longer one goes on and ends it */
	CHECK(shale_bindings_handle_key(&server, 0, XKB_KEY_x, false, &replay));
	CHECK(server.binds.table_depth == 1);
	CHECK(shale_bindings_handle_key(&server, 0, XKB_KEY_k, false, &replay));
	CHECK(server.binds.table_depth == 2);
	CHECK(shale_bindings_handle_key(&server, 0, j, false, &replay));
	CHECK(wait_for_marker("locked_deep", 1000));
	CHECK(server.binds.table_depth == -1 && server.binds.table_candidates == NULL);

	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, r, false, &replay));
	CHECK(shale_bindings_handle_key(&server, 0, h, false, &replay));
	CHECK(shale_bindings_handle_key(&server, 0, escape, false, &replay));
	CHECK(server.binds.table_depth == -1);
	CHECK(server.binds.depth == 0);

	bool handled = shale_bindings_handle_key(&server, 0, j, false, &replay);
	CHECK(!handled);

	teardown_server(&server);
}

static void test_release_binding(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	touch_argv(argv, "released");
	CHECK(shale_bindings_add(&server, "@space", argv, 3, err, sizeof(err)));

	bool replay = false;
	xkb_keysym_t space = xkb_keysym_from_name("space", XKB_KEYSYM_CASE_INSENSITIVE);

	CHECK(shale_bindings_handle_key(&server, 0, space, false, &replay));
	CHECK(!replay);
	CHECK(!wait_for_marker("released", 100));

	CHECK(shale_bindings_handle_key(&server, 0, space, true, &replay));
	CHECK(wait_for_marker("released", 1000));

	teardown_server(&server);
}

/* The press of the second chord comes before its release, and must not end the chain. */
static void test_release_chord_in_chain(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	touch_argv(argv, "chain_release");
	CHECK(shale_bindings_add(&server, "super+w;~@e", argv, 3, err, sizeof(err)));

	bool replay = false;
	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, XKB_KEY_w, false, &replay));
	CHECK(!replay);
	CHECK(shale_bindings_handle_key(&server, 0, XKB_KEY_w, true, &replay));
	CHECK(shale_bindings_handle_key(&server, 0, XKB_KEY_e, false, &replay));
	CHECK(replay);
	CHECK(server.binds.depth == 1);
	CHECK(!wait_for_marker("chain_release", 100));
	CHECK(shale_bindings_handle_key(&server, 0, XKB_KEY_e, true, &replay));
	CHECK(wait_for_marker("chain_release", 1000));
	CHECK(server.binds.depth == 0);

	teardown_server(&server);
}

static void test_replay_flag(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	touch_argv(argv, "replayed");
	CHECK(shale_bindings_add(&server, "~super+space", argv, 3, err, sizeof(err)));

	bool replay = false;
	xkb_keysym_t space = xkb_keysym_from_name("space", XKB_KEYSYM_CASE_INSENSITIVE);
	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, space, false, &replay));
	CHECK(replay);
	CHECK(wait_for_marker("replayed", 1000));

	teardown_server(&server);
}

static void test_binding_repeat_until_release(void) {
	struct shale_server server;
	setup_server(&server);
	shale_config_set(&server, "bindings.repeat_delay_ms", "20");
	shale_config_set(&server, "bindings.repeat_interval_ms", "20");
	char err[256];
	char *argv[4];
	append_argv(argv, "repeat");
	CHECK(shale_bindings_add(&server, "super+Left", argv, 3, err, sizeof(err)));

	bool replay = false;
	xkb_keysym_t left = xkb_keysym_from_name("Left", XKB_KEYSYM_CASE_INSENSITIVE);
	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, left, false, &replay));
	struct wl_event_loop *loop = wl_display_get_event_loop(server.wl_display);
	for (int i = 0; i < 5; i++) {
		wl_event_loop_dispatch(loop, 30);
	}
	/* Count forks, not marker bytes: a child forked before the release can
	 * still write its marker after it under load. */
	CHECK(server.children != NULL && server.children->next != NULL);

	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, left, true, &replay));
	const struct shale_child *newest = server.children;
	for (int i = 0; i < 3; i++) {
		wl_event_loop_dispatch(loop, 30);
	}
	CHECK(server.children == newest);

	/* Modal input routing may consume the physical release before the
	 * binding matcher sees it. The input layer uses this explicit cleanup
	 * hook. */
	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, left, false, &replay));
	CHECK(server.binds.repeat_binding != NULL);
	shale_bindings_stop_repeat(&server);
	CHECK(server.binds.repeat_binding == NULL);

	teardown_server(&server);
}

static void test_binding_does_not_repeat_by_default(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	bool replay = false;
	xkb_keysym_t left = xkb_keysym_from_name("Left", XKB_KEYSYM_CASE_INSENSITIVE);

	append_argv(argv, "no-repeat");
	CHECK(shale_bindings_add(&server, "super+Left", argv, 3, err, sizeof(err)));
	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, left, false, &replay));
	CHECK(wait_for_marker("no-repeat", 1000));

	struct wl_event_loop *loop = wl_display_get_event_loop(server.wl_display);
	for (int i = 0; i < 8; i++) {
		wl_event_loop_dispatch(loop, 30);
	}
	CHECK(server.children != NULL && server.children->next == NULL);
	CHECK(server.binds.repeat_binding == NULL);

	teardown_server(&server);
}

static void test_session_lock_cancels_bindings(void) {
	struct shale_server server;
	setup_server(&server);
	char err[256];
	char *argv[4];
	bool replay = false;
	append_argv(argv, "locked-repeat");
	CHECK(shale_bindings_add(&server, "super+Left", argv, 3, err, sizeof(err)));
	shale_config_set(&server, "bindings.repeat_delay_ms", "20");
	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, XKB_KEY_Left, false, &replay));
	CHECK(wait_for_marker("locked-repeat", 1000));
	CHECK(server.binds.repeat_binding != NULL);
	/* Simulate the independent lock state after a client has disappeared.
	 * The timer must not run another command even without explicit cancel.
	 */
	server.session_locked = true;
	server.session_lock = NULL;
	struct wl_event_loop *loop = wl_display_get_event_loop(server.wl_display);
	for (int i = 0; i < 4; i++) {
		wl_event_loop_dispatch(loop, 30);
	}
	CHECK(server.children != NULL && server.children->next == NULL);
	CHECK(server.binds.repeat_binding == NULL);
	CHECK(!shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, XKB_KEY_Left, false, &replay));
	CHECK(!replay);
	/* A prefix must not survive locking and execute its suffix on unlock.
	 */
	server.session_locked = false;
	touch_argv(argv, "locked-chain");
	CHECK(shale_bindings_add(&server, "super+w:h", argv, 3, err, sizeof(err)));
	CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, XKB_KEY_w, false, &replay));
	CHECK(server.binds.depth != 0);
	shale_bindings_cancel(&server);
	CHECK(server.binds.depth == 0);
	CHECK(server.binds.table_depth == -1);
	CHECK(!shale_bindings_handle_key(&server, 0, XKB_KEY_h, false, &replay));
	CHECK(!wait_for_marker("locked-chain", 100));
	teardown_server(&server);
}

static void test_freed_binding_stops_repeat(void) {
	enum free_path { REMOVE, REBIND };
	static const enum free_path cases[] = {REMOVE, REBIND};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct shale_server server;
		setup_server(&server);
		shale_config_set(&server, "bindings.repeat_delay_ms", "20");
		shale_config_set(&server, "bindings.repeat_interval_ms", "20");
		char err[256];
		char *argv[4];
		bool replay = false;
		append_argv(argv, "freed-repeat");
		CHECK(shale_bindings_add_lua(&server, "super+Left", argv, 3, err, sizeof(err)));
		CHECK(shale_bindings_handle_key(&server, WLR_MODIFIER_LOGO, XKB_KEY_Left, false,
						&replay));
		CHECK(server.binds.repeat_binding != NULL);
		switch (cases[i]) {
		case REMOVE:
			CHECK(shale_bindings_remove(&server, "super+Left"));
			break;
		case REBIND:
			CHECK(shale_bindings_add(&server, "super+Left", argv, 3, err, sizeof(err)));
			break;
		}
		CHECK(server.binds.repeat_binding == NULL);
		/* The timer must not read the freed binding (ASan catches it). */
		struct wl_event_loop *loop = wl_display_get_event_loop(server.wl_display);
		for (int j = 0; j < 3; j++) {
			wl_event_loop_dispatch(loop, 30);
		}
		teardown_server(&server);
	}
}

int main(void) {
	make_tmpdir();

	test_combo_parse_forms();
	test_list_and_remove();
	test_single_chord_fires();
	test_lock_modifiers_ignored();
	test_shift_level0_keysym_stable();
	test_unrelated_key_not_handled();
	test_one_shot_chain();
	test_one_shot_chain_abort_and_retry();
	test_locked_chain();
	test_release_binding();
	test_release_chord_in_chain();
	test_replay_flag();
	test_binding_repeat_until_release();
	test_binding_does_not_repeat_by_default();
	test_session_lock_cancels_bindings();
	test_freed_binding_stops_repeat();

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_bindings: all tests passed\n");
	return 0;
}
