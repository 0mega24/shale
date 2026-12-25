// SPDX-License-Identifier: BSD-2-Clause
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <wlr/types/wlr_keyboard.h>

#include "events/changed.h"
#include "ipc/server.h"
#include "ipc/strbuf.h"
#include "shale.h"

struct modname_entry {
	const char *name;
	uint32_t bit;
};

static const struct modname_entry modnames[] = {
    {"super", WLR_MODIFIER_LOGO}, {"hyper", WLR_MODIFIER_LOGO},	  {"shift", WLR_MODIFIER_SHIFT},
    {"ctrl", WLR_MODIFIER_CTRL},  {"control", WLR_MODIFIER_CTRL}, {"alt", WLR_MODIFIER_ALT},
    {"mod1", WLR_MODIFIER_ALT},	  {"mod2", WLR_MODIFIER_MOD2},	  {"mod3", WLR_MODIFIER_MOD3},
    {"mod4", WLR_MODIFIER_LOGO},  {"mod5", WLR_MODIFIER_MOD5},	  {"lock", WLR_MODIFIER_CAPS},
};

bool shale_modifier_from_name(const char *name, uint32_t *out) {
	for (size_t i = 0; i < sizeof(modnames) / sizeof(modnames[0]); i++) {
		if (strcasecmp(name, modnames[i].name) == 0) {
			*out = modnames[i].bit;
			return true;
		}
	}
	return false;
}

static bool parse_chord(char *token, struct shale_chord *out, char *err, size_t errlen) {
	if (*token == '\0') {
		snprintf(err, errlen, "empty chord");
		return false;
	}

	char *parts[SHALE_MAX_CHAIN_LEN * 2];
	int n = 0;
	char *save = NULL;
	for (char *p = strtok_r(token, "+", &save);
	     p != NULL && n < (int)(sizeof(parts) / sizeof(parts[0]));
	     p = strtok_r(NULL, "+", &save)) {
		parts[n++] = p;
	}
	if (n == 0) {
		snprintf(err, errlen, "empty chord");
		return false;
	}

	/* '~'/'@' may lead the whole chord or just the keysym token; both
	 * accepted. */
	unsigned int flags = 0;
	for (int i = 0; i < n; i++) {
		while (parts[i][0] == '~' || parts[i][0] == '@') {
			if (parts[i][0] == '~') {
				flags |= CHORD_REPLAY;
			} else {
				flags |= CHORD_RELEASE;
			}
			parts[i]++;
		}
	}

	if (parts[n - 1][0] == '\0') {
		snprintf(err, errlen, "empty chord");
		return false;
	}

	uint32_t modifiers = 0;
	for (int i = 0; i < n - 1; i++) {
		if (parts[i][0] == '\0') {
			snprintf(err, errlen, "empty modifier");
			return false;
		}
		uint32_t bit;
		if (!shale_modifier_from_name(parts[i], &bit)) {
			snprintf(err, errlen, "unknown modifier '%s'", parts[i]);
			return false;
		}
		modifiers |= bit;
	}

	xkb_keysym_t sym = shale_trigger_from_name(parts[n - 1]);
	if (sym != XKB_KEY_NoSymbol && !shale_trigger_has_release(sym) && flags != 0) {
		snprintf(err, errlen, "'%s' takes no ~ or @", parts[n - 1]);
		return false;
	}
	if (shale_trigger_is_switch(sym) && modifiers != 0) {
		snprintf(err, errlen, "'%s' stands alone", parts[n - 1]);
		return false;
	}
	if (sym == XKB_KEY_NoSymbol) {
		sym = xkb_keysym_from_name(parts[n - 1], XKB_KEYSYM_CASE_INSENSITIVE);
	}
	if (sym == XKB_KEY_NoSymbol) {
		snprintf(err, errlen, "unknown keysym '%s'", parts[n - 1]);
		return false;
	}

	out->modifiers = modifiers;
	out->keysym = sym;
	out->flags = flags;
	return true;
}

static bool parse_combo(const char *combo, struct shale_binding *out, char *err, size_t errlen) {
	char buf[256];
	snprintf(buf, sizeof(buf), "%s", combo);
	out->chord_count = 0;
	xkb_keysym_t gesture = shale_gesture_from_name(combo);
	if (gesture != XKB_KEY_NoSymbol) {
		out->chords[0] = (struct shale_chord){.keysym = gesture};
		out->chord_count = 1;
		snprintf(out->combo, sizeof(out->combo), "%s", combo);
		return true;
	}

	char *p = buf;
	while (true) {
		char *start = p;
		while (*p != '\0' && *p != ';' && *p != ':') {
			p++;
		}
		char sep = *p;
		if (*p != '\0') {
			*p = '\0';
		}
		if (out->chord_count >= SHALE_MAX_CHAIN_LEN) {
			snprintf(err, errlen, "chain too long (max %d chords)",
				 SHALE_MAX_CHAIN_LEN);
			return false;
		}
		if (!parse_chord(start, &out->chords[out->chord_count], err, errlen)) {
			return false;
		}
		if (shale_trigger_is_switch(out->chords[out->chord_count].keysym) &&
		    (out->chord_count > 0 || sep != '\0')) {
			snprintf(err, errlen, "'%s' stands alone", start);
			return false;
		}
		out->chord_count++;
		if (sep == '\0') {
			break;
		}
		out->table_after[out->chord_count - 1] = (sep == ':');
		p++;
	}

	snprintf(out->combo, sizeof(out->combo), "%s", combo);
	return true;
}

/* Caps Lock and Num Lock change no chord. */
static uint32_t without_locks(uint32_t modifiers) {
	return modifiers & ~(uint32_t)(WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2);
}

static bool chord_matches(const struct shale_chord *c, uint32_t modifiers, bool released,
			  xkb_keysym_t keysym) {
	bool want_release = (c->flags & CHORD_RELEASE) != 0;
	if (want_release != released) {
		return false;
	}
	if (c->keysym != keysym) {
		return false;
	}
	return without_locks(modifiers) == c->modifiers;
}

/* The press before the release that an @ chord waits for. It belongs to the chord, so no window
 * gets it, and it ends no chain. With ~ the window gets it too. */
static bool press_of_release_chord(const struct shale_chord *c, uint32_t modifiers, bool released,
				   xkb_keysym_t keysym, bool *out_replay) {
	if (released || !chord_matches(c, modifiers, true, keysym)) {
		return false;
	}
	*out_replay = (c->flags & CHORD_REPLAY) != 0;
	return true;
}

/* The words after shalec when the command is that alone, with nothing in it for a shell. They lie
 * in text. 0: it needs a process, as watch and the options of shalec itself do. */
static int words_for_shale(const struct shale_binding *b, char text[SHALE_BINDING_COMMAND_SIZE],
			   char *argv[IPC_MAX_ARGV]) {
	int argc = 0;
	bool shell = b->command_argc == 3 && strcmp(b->command_argv[0], "/bin/sh") == 0 &&
		     strcmp(b->command_argv[1], "-c") == 0;
	if (shell) {
		snprintf(text, SHALE_BINDING_COMMAND_SIZE, "%s", b->command_argv[2]);
		if (strpbrk(text, "\n\"'\\$`|&;<>()*?[]{}#") != NULL || !shale_is_text(text)) {
			return 0;
		}
		char *rest;
		for (char *word = strtok_r(text, " \t", &rest); word != NULL;
		     word = strtok_r(NULL, " \t", &rest)) {
			bool home = word[0] == '~' && !isalpha((unsigned char)word[1]);
			if (home || argc > IPC_MAX_ARGV) {
				return 0;
			}
			if (argc > 0) {
				argv[argc - 1] = word;
			} else if (strcmp(word, "shalec") != 0) {
				return 0;
			}
			argc++;
		}
		argc--;
	} else if (strcmp(b->command_argv[0], "shalec") == 0) {
		for (; argc < b->command_argc - 1; argc++) {
			argv[argc] = text + (ptrdiff_t)argc * 256;
			memcpy(argv[argc], b->command_argv[argc + 1], 256);
		}
	}
	return argc > 0 && argv[0][0] != '-' && strcmp(argv[0], "watch") != 0 ? argc : 0;
}

/* The last step of its callers: a Lua function or a command can free the bind and end the chain. */
static void run_command(struct shale_server *server, struct shale_binding *b) {
	if (b->lua_function != 0) {
		shale_lua_run_bind(server, b);
		return;
	}
	char text[SHALE_BINDING_COMMAND_SIZE], *words[IPC_MAX_ARGV];
	int count = words_for_shale(b, text, words);
	if (count > 0) {
		char combo[sizeof(b->combo)];
		memcpy(combo, b->combo, sizeof(combo));
		struct ipc_response response = shale_ipc_run(server, count, words);
		if (response.wrong_words) {
			shale_config_report_error(server, "bind('%s'): %s", combo,
						  response.payload);
		} else if (!response.ok) {
			shale_log_error("bind('%s'): %s", combo, response.payload);
		}
		free(response.payload);
		return;
	}
	pid_t pid = fork();
	if (pid == 0) {
		setsid();
		shale_child_reset_signals();
		char *argv[SHALE_MAX_BIND_ARGS + 1];
		for (int i = 0; i < b->command_argc; i++) {
			argv[i] = b->command_argv[i];
		}
		argv[b->command_argc] = NULL;
		execvp(argv[0], argv);
		shale_log_error("cannot run %s: %s", argv[0], strerror(errno));
		_exit(1);
	} else if (pid > 0) {
		/* The last word is the whole command of a shell. */
		shale_child_watch(&server->children, pid, b->command_argv[b->command_argc - 1]);
	}
}

static void stop_repeat(struct shale_binds *binds) {
	binds->repeat_binding = NULL;
	if (binds->repeat_timer != NULL) {
		wl_event_source_timer_update(binds->repeat_timer, 0);
	}
}

void shale_bindings_stop_repeat(struct shale_server *server) {
	if (server != NULL) {
		stop_repeat(&server->binds);
	}
}

static int repeat_timer_cb(void *data) {
	struct shale_server *server = data;
	struct shale_binds *binds = &server->binds;
	if (binds->repeat_binding == NULL ||
	    (server->session_locked && !binds->repeat_binding->options.while_locked)) {
		stop_repeat(binds);
		return 0;
	}
	struct shale_binding *b = binds->repeat_binding;
	int interval = b->options.repeat_interval_ms >= 0
			   ? b->options.repeat_interval_ms
			   : shale_config_get_int(server, "bindings.repeat_interval_ms", 40);
	if (interval > 0) {
		wl_event_source_timer_update(binds->repeat_timer, interval);
	} else {
		stop_repeat(binds);
	}
	run_command(server, b);
	return 0;
}

static void start_repeat(struct shale_server *server, struct shale_binding *b) {
	/* -1 inherits the global value, read when the key fires. */
	int delay = b->options.repeat_delay_ms >= 0
			? b->options.repeat_delay_ms
			: shale_config_get_int(server, "bindings.repeat_delay_ms", 0);
	int interval = b->options.repeat_interval_ms >= 0
			   ? b->options.repeat_interval_ms
			   : shale_config_get_int(server, "bindings.repeat_interval_ms", 40);
	if (delay <= 0 || interval <= 0) {
		stop_repeat(&server->binds);
		return;
	}
	server->binds.repeat_binding = b;
	wl_event_source_timer_update(server->binds.repeat_timer, delay);
}

static void append_candidate(struct shale_binding ***arr, int *count, int *cap,
			     struct shale_binding *b) {
	if (*count >= *cap) {
		if (*cap == 0) {
			*cap = 8;
		} else {
			*cap *= 2;
		}
		*arr = (struct shale_binding **)shale_xrealloc((void *)*arr,
							       (size_t)*cap * sizeof(**arr));
	}
	(*arr)[(*count)++] = b;
}

static void chain_changed(struct shale_binds *binds) {
	struct shale_server *server = wl_container_of(binds, server, binds);
	binds->chain_changes++;
	shale_events_changed(server, SHALE_EVENTS_SESSION);
}

static void start_chain_timeout(struct shale_server *server) {
	wl_event_source_timer_update(
	    server->binds.chain_timeout,
	    shale_config_get_int(server, "bindings.chain_timeout_ms", 1000));
}

static void reset_chain(struct shale_binds *binds) {
	if (binds->depth > 0 || binds->table_depth >= 0) {
		chain_changed(binds);
	}
	binds->depth = 0;
	binds->table_depth = -1;
	free((void *)binds->candidates);
	binds->candidates = NULL;
	binds->candidate_count = 0;
	free((void *)binds->table_candidates);
	binds->table_candidates = NULL;
	binds->table_candidate_count = 0;
	if (binds->chain_timeout != NULL) {
		wl_event_source_timer_update(binds->chain_timeout, 0);
	}
}

static bool is_candidate(struct shale_binding *const *candidates, int count,
			 const struct shale_binding *b) {
	int i = 0;
	while (i < count && candidates[i] != b) {
		i++;
	}
	return i < count;
}

/* Ends the repeat or the chain that points to the bind. */
static void free_binding(struct shale_binds *binds, struct shale_binding *b) {
	if (binds->repeat_binding == b) {
		stop_repeat(binds);
	}
	if (is_candidate(binds->candidates, binds->candidate_count, b) ||
	    is_candidate(binds->table_candidates, binds->table_candidate_count, b)) {
		reset_chain(binds);
	}
	wl_list_remove(&b->link);
	free(b);
}

void shale_bindings_cancel(struct shale_server *server) {
	stop_repeat(&server->binds);
	reset_chain(&server->binds);
}

static int chain_timeout_cb(void *data) {
	struct shale_server *server = data;
	reset_chain(&server->binds);
	return 0;
}

void shale_bindings_init(struct shale_server *server) {
	wl_list_init(&server->binds.bindings);
	server->binds.depth = 0;
	server->binds.table_depth = -1;
	struct wl_event_loop *loop = wl_display_get_event_loop(server->wl_display);
	server->binds.chain_timeout = wl_event_loop_add_timer(loop, chain_timeout_cb, server);
	server->binds.repeat_timer = wl_event_loop_add_timer(loop, repeat_timer_cb, server);
}

void shale_bindings_add_defaults(struct shale_server *server) {
	char err[256];
	char *overview[] = {"shalec", "overview", "toggle"};
	if (!shale_bindings_add(server, "super+Tab", overview, 3, err, sizeof(err))) {
		fprintf(stderr, "failed to add default overview binding: %s\n", err);
	}
}

void shale_bindings_finish(struct shale_server *server) {
	shale_bindings_cancel(server);
	if (server->binds.repeat_timer != NULL) {
		wl_event_source_remove(server->binds.repeat_timer);
		server->binds.repeat_timer = NULL;
	}
	if (server->binds.chain_timeout != NULL) {
		wl_event_source_remove(server->binds.chain_timeout);
		server->binds.chain_timeout = NULL;
	}
	struct shale_binding *b, *tmp;
	wl_list_for_each_safe(b, tmp, &server->binds.bindings, link) {
		wl_list_remove(&b->link);
		free(b);
	}
}

static bool bindings_add(struct shale_server *server, const char *combo, char **argv, int argc,
			 bool from_lua, char *err, size_t errlen) {
	if (argc <= 0 || argc > SHALE_MAX_BIND_ARGS) {
		snprintf(err, errlen, "invalid command argument count");
		return false;
	}

	shale_bindings_remove(server, combo);

	struct shale_binding *b = shale_xcalloc(1, sizeof(*b));
	if (!parse_combo(combo, b, err, errlen)) {
		free(b);
		return false;
	}

	b->command_argc = argc;
	for (int i = 0; i < argc; i++) {
		snprintf(b->command_argv[i], sizeof(b->command_argv[i]), "%s", argv[i]);
	}
	b->from_lua = from_lua;
	b->options = SHALE_BIND_OPTIONS_NONE;

	wl_list_insert(server->binds.bindings.prev, &b->link);
	return true;
}

bool shale_binding_check(const char *combo, char *err, size_t errlen) {
	struct shale_binding *b = shale_xcalloc(1, sizeof(*b));
	bool ok = parse_combo(combo, b, err, errlen);
	free(b);
	return ok;
}

bool shale_binding_can_run_locked(const char *combo) {
	char err[256];
	struct shale_binding *b = shale_xcalloc(1, sizeof(*b));
	bool can = parse_combo(combo, b, err, sizeof(err)) && b->chord_count == 1 &&
		   !shale_trigger_is_other(b->chords[0].keysym);
	free(b);
	return can;
}

bool shale_bindings_add(struct shale_server *server, const char *combo, char **argv, int argc,
			char *err, size_t errlen) {
	return bindings_add(server, combo, argv, argc, false, err, errlen);
}

bool shale_bindings_add_lua(struct shale_server *server, const char *combo, char **argv, int argc,
			    char *err, size_t errlen) {
	return bindings_add(server, combo, argv, argc, true, err, errlen);
}

struct shale_binding *shale_bindings_find(struct shale_server *server, const char *combo) {
	struct shale_binding *b;
	wl_list_for_each(b, &server->binds.bindings, link) {
		if (strcmp(b->combo, combo) == 0) {
			return b;
		}
	}
	return NULL;
}

bool shale_bindings_shadow_ipc(struct shale_server *server, const char *combo) {
	struct shale_binding key;
	char err[128];
	if (!parse_combo(combo, &key, err, sizeof(err))) {
		return false;
	}
	struct shale_binding *b;
	wl_list_for_each(b, &server->binds.bindings, link) {
		int n = b->chord_count < key.chord_count ? b->chord_count : key.chord_count;
		int i = 0;
		while (i < n && b->chords[i].keysym == key.chords[i].keysym &&
		       b->chords[i].modifiers == key.chords[i].modifiers &&
		       ((b->chords[i].flags ^ key.chords[i].flags) & CHORD_RELEASE) == 0) {
			i++;
		}
		if (i == n && !b->from_lua) {
			return true;
		}
	}
	return false;
}

bool shale_bindings_remove(struct shale_server *server, const char *combo) {
	struct shale_binding *b;
	wl_list_for_each(b, &server->binds.bindings, link) {
		if (strcmp(b->combo, combo) == 0) {
			free_binding(&server->binds, b);
			return true;
		}
	}
	return false;
}

void shale_binding_command_text(const struct shale_binding *b,
				char text[SHALE_BINDING_COMMAND_SIZE]) {
	size_t used = 0;
	text[0] = '\0';
	for (int i = 0; i < b->command_argc; i++) {
		if (i > 0) {
			text[used++] = ' ';
		}
		used += (size_t)snprintf(text + used, SHALE_BINDING_COMMAND_SIZE - used, "%s",
					 b->command_argv[i]);
	}
}

void shale_binding_chord_text(const struct shale_binding *b, int index, char text[256]) {
	const char *start = b->combo;
	for (int i = 0; i < index; i++) {
		start += strcspn(start, ";:") + 1;
	}
	snprintf(text, sizeof(b->combo), "%.*s", (int)strcspn(start, ";:"), start);
}

char *shale_bindings_list(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	struct shale_binding *b;
	wl_list_for_each(b, &server->binds.bindings, link) {
		char command[SHALE_BINDING_COMMAND_SIZE];
		shale_binding_command_text(b, command);
		if (b->link.prev != &server->binds.bindings) {
			sb_append(&sb, ",");
		}
		sb_append(&sb, "{\"keys\":");
		json_escape_append(&sb, b->combo);
		sb_append(&sb, ",\"command\":");
		json_escape_append(&sb, command);
		if (b->options.label[0] != '\0') {
			sb_append(&sb, ",\"label\":");
			json_escape_append(&sb, b->options.label);
		}
		if (b->options.while_locked) {
			sb_append(&sb, ",\"while_locked\":true");
		}
		if (b->options.repeat_delay_ms >= 0) {
			sb_appendf(&sb, ",\"repeat_delay_ms\":%d", b->options.repeat_delay_ms);
		}
		if (b->options.repeat_interval_ms >= 0) {
			sb_appendf(&sb, ",\"repeat_interval_ms\":%d",
				   b->options.repeat_interval_ms);
		}
		sb_append(&sb, "}");
	}
	sb_append(&sb, "]");
	return sb.data;
}

/* The next chord matches, for its press or its release. A key asks no one: it can also end a chain.
 */
bool shale_bindings_want(struct shale_server *server, uint32_t modifiers, xkb_keysym_t keysym) {
	const struct shale_binds *binds = &server->binds;
	const struct shale_binding *b;
	wl_list_for_each(b, &binds->bindings, link) {
		int next = 0;
		if (is_candidate(binds->table_candidates, binds->table_candidate_count, b)) {
			next = binds->table_depth;
		} else if (is_candidate(binds->candidates, binds->candidate_count, b)) {
			next = binds->depth;
		} else if (binds->depth > 0) {
			continue;
		}
		const struct shale_chord *chord = &b->chords[next];
		if (chord_matches(chord, modifiers, (chord->flags & CHORD_RELEASE) != 0, keysym)) {
			return true;
		}
	}
	return false;
}

static struct shale_binding *find_alone(struct shale_server *server, xkb_keysym_t keysym) {
	struct shale_binding *b;
	wl_list_for_each(b, &server->binds.bindings, link) {
		if (b->chords[0].keysym == keysym) {
			return b;
		}
	}
	return NULL;
}

bool shale_bindings_have_alone(struct shale_server *server, xkb_keysym_t keysym) {
	return find_alone(server, keysym) != NULL;
}

void shale_bindings_run_alone(struct shale_server *server, xkb_keysym_t keysym) {
	struct shale_binding *b = find_alone(server, keysym);
	if (b != NULL) {
		run_command(server, b);
	}
}

/* Shift, Ctrl, AltGr, Caps Lock and so on: the ranges of IsModifierKey() in Xutil.h. */
static bool is_modifier(xkb_keysym_t keysym) {
	return (keysym >= XKB_KEY_Shift_L && keysym <= XKB_KEY_Hyper_R) ||
	       (keysym >= XKB_KEY_ISO_Lock && keysym <= XKB_KEY_ISO_Level5_Lock) ||
	       keysym == XKB_KEY_Mode_switch || keysym == XKB_KEY_Num_Lock;
}

struct chord_key {
	uint32_t modifiers;
	xkb_keysym_t keysym;
	bool released;
};

/* The binds that the keys so far match, or those of the open table, and which chord is next. */
struct open_chain {
	struct shale_binding **binds;
	int count, next;
	bool is_table;
};

static struct open_chain get_open_chain(const struct shale_binds *binds) {
	if (binds->table_depth >= 0) {
		return (struct open_chain){binds->table_candidates, binds->table_candidate_count,
					   binds->table_depth, true};
	}
	return (struct open_chain){binds->candidates, binds->candidate_count, binds->depth, false};
}

/* The first bind that has no chord after the next one, or NULL. */
static struct shale_binding *find_complete(const struct open_chain *chain) {
	for (int i = 0; i < chain->count; i++) {
		if (chain->binds[i]->chord_count == chain->next + 1) {
			return chain->binds[i];
		}
	}
	return NULL;
}

/* What the last chord of a bind says about its key. The command comes later: it can change the
 * chain, so that has to be done before. */
static void take_last_key(struct shale_server *server, struct shale_binding *b, bool released,
			  bool *out_replay) {
	unsigned flags = b->chords[b->chord_count - 1].flags;
	*out_replay = (flags & CHORD_REPLAY) != 0;
	if (!released && (flags & CHORD_RELEASE) == 0) {
		start_repeat(server, b);
	}
}

static bool start_chain(struct shale_server *server, const struct chord_key *key,
			bool *out_replay) {
	struct shale_binds *binds = &server->binds;
	struct shale_binding **matches = NULL;
	int count = 0, cap = 0;
	struct shale_binding *b;
	wl_list_for_each(b, &binds->bindings, link) {
		if (chord_matches(&b->chords[0], key->modifiers, key->released, key->keysym)) {
			append_candidate(&matches, &count, &cap, b);
		}
	}
	if (count == 0) {
		wl_list_for_each(b, &binds->bindings, link) {
			if (press_of_release_chord(&b->chords[0], key->modifiers, key->released,
						   key->keysym, out_replay)) {
				return true;
			}
		}
		return false;
	}

	struct shale_binding *complete =
	    find_complete(&(struct open_chain){matches, count, 0, false});
	if (complete != NULL) {
		free((void *)matches);
		take_last_key(server, complete, key->released, out_replay);
		run_command(server, complete);
		return true;
	}

	binds->candidates = matches;
	binds->candidate_count = count;
	binds->depth = 1;
	chain_changed(binds);
	start_chain_timeout(server);
	return true;
}

/* A press that no bind of the chain has next. */
static bool handle_other_press(struct shale_server *server, const struct open_chain *chain,
			       const struct chord_key *key, bool *out_replay) {
	/* The next chord can start with a modifier, which is no key of the chain: the window gets
	 * it, and the time for the next key starts again. */
	bool modifier = is_modifier(key->keysym);
	if (modifier && !chain->is_table) {
		start_chain_timeout(server);
	}
	for (int i = 0; i < chain->count; i++) {
		if (press_of_release_chord(&chain->binds[i]->chords[chain->next], key->modifiers,
					   key->released, key->keysym, out_replay)) {
			return true;
		}
	}
	if (modifier) {
		return false;
	}
	if (chain->is_table) {
		return true;
	}
	reset_chain(&server->binds);
	return start_chain(server, key, out_replay);
}

/* The chain ends with a complete bind, but for a table: that stays open for its next key. */
static void leave_chain(struct shale_binds *binds, const struct open_chain *chain,
			const struct shale_binding *complete) {
	assert(chain->next > 0);
	/* the separator before the last chord */
	if (!complete->table_after[chain->next - 1]) {
		reset_chain(binds);
		return;
	}
	if (!chain->is_table) {
		binds->table_candidates = chain->binds;
		binds->table_candidate_count = chain->count;
		binds->table_depth = chain->next;
		binds->candidates = NULL;
		binds->candidate_count = 0;
	}
	binds->depth = chain->next + 1;
	chain_changed(binds);
	wl_event_source_timer_update(binds->chain_timeout, 0);
}

static bool continue_chain(struct shale_server *server, const struct chord_key *key,
			   bool *out_replay) {
	struct shale_binds *binds = &server->binds;
	if (!key->released && key->keysym == XKB_KEY_Escape && without_locks(key->modifiers) == 0) {
		reset_chain(binds);
		return true;
	}

	const struct open_chain chain = get_open_chain(binds);
	struct shale_binding **matches = NULL;
	int count = 0, cap = 0;
	for (int i = 0; i < chain.count; i++) {
		if (chord_matches(&chain.binds[i]->chords[chain.next], key->modifiers,
				  key->released, key->keysym)) {
			append_candidate(&matches, &count, &cap, chain.binds[i]);
		}
	}
	if (count == 0) {
		/* The keys of the chords before go up now, as W and Super between `super+w` and
		 * `e`. That ends no chain. */
		return key->released || handle_other_press(server, &chain, key, out_replay);
	}

	struct shale_binding *complete =
	    find_complete(&(struct open_chain){matches, count, chain.next, chain.is_table});
	if (complete != NULL) {
		free((void *)matches);
		take_last_key(server, complete, key->released, out_replay);
		leave_chain(binds, &chain, complete);
		run_command(server, complete);
		return true;
	}

	free((void *)chain.binds);
	chain_changed(binds);
	if (chain.is_table) {
		binds->table_candidates = matches;
		binds->table_candidate_count = count;
		binds->table_depth = chain.next + 1;
	} else {
		binds->candidates = matches;
		binds->candidate_count = count;
		binds->depth = chain.next + 1;
		start_chain_timeout(server);
	}
	return true;
}

/* Under a lock: one key of a bind that says so, and never a chain or a table. */
static bool run_while_locked(struct shale_server *server, const struct chord_key *key,
			     bool *out_replay) {
	struct shale_binding *b;
	wl_list_for_each(b, &server->binds.bindings, link) {
		if (b->options.while_locked &&
		    chord_matches(&b->chords[0], key->modifiers, key->released, key->keysym)) {
			take_last_key(server, b, key->released, out_replay);
			run_command(server, b);
			return true;
		}
	}
	wl_list_for_each(b, &server->binds.bindings, link) {
		if (b->options.while_locked &&
		    press_of_release_chord(&b->chords[0], key->modifiers, key->released,
					   key->keysym, out_replay)) {
			return true;
		}
	}
	return false;
}

bool shale_bindings_handle_key(struct shale_server *server, uint32_t modifiers, xkb_keysym_t keysym,
			       bool released, bool *out_replay) {
	struct shale_binds *binds = &server->binds;
	const struct chord_key key = {modifiers, keysym, released};
	*out_replay = false;
	if (server->session_locked) {
		reset_chain(binds);
		return run_while_locked(server, &key, out_replay);
	}
	if (released) {
		bool had_repeat = binds->repeat_binding != NULL;
		stop_repeat(binds);
		if (had_repeat) {
			return true;
		}
	}
	return binds->depth == 0 ? start_chain(server, &key, out_replay)
				 : continue_chain(server, &key, out_replay);
}
