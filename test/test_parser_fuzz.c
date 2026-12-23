// SPDX-License-Identifier: BSD-2-Clause
/* shale-tzy.1.20: damaged input must not crash the IPC, selector and JSON parsers, and each refusal
 * must say why. The seed is fixed, so a failure comes back in each run. The sanitizer build also
 * reports reads and writes past the end of the input or of a field. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"
#include "json_parse.h"
#include "ipc/wire.h"

#define ROUNDS 20000
#define MAX_INPUT 4096

static int failures = 0;

/* One of each verb and argument form in docs/ipc.md. A space ends an argument. */
static const char *const commands[] = {
    "node -f west -a next.local -d ^2 -m eDP-1 -n biggest -s 0x12",
    "node 7 -g sticky=on -g urgent -l above -t floating -p ~west -o 0.3 -r 0.7",
    "node last.!hidden -v 10 -20 -v north -z left -5 5 -F horizontal -E -B -C forward",
    "node -i --split east 4 --chord south -D next center -c -k",
    "desktop ^2/3 -f -a next -m prev -s DP-1/web -l monocle -n mail -R",
    "workspace focused/^1 -r --add-void DP-1/web",
    "monitor DP-1 -f -d 1 2 3 -a web mail -o mail web -s next -n desk --primary",
    "monitor --mode 1920x1080@59.94Hz --scale 1.5 --pos -1920,0 --transform 90 --vrr on",
    "monitor DEL:U2720Q:ABC123 --enabled false --mirror off --mirror HDMI-A-1",
    "group -r desk DEL:U2720Q:ABC123 --policy desk park --fallback desk side",
    "group -g work desk:1 side:web -a work -m desk DP-1",
    "query -N -D -M -T -H -S -R -G --windows --effects --perf --blur --json",
    "query -T -m focused -d ^1 -n newest.window",
    "rule -a firefox state=floating desktop=^2 opacity=0.9",
    "rule -r 3",
    "config -m DP-1 window_gap 12",
    "config -r desk border_width",
    "wm --bind super+j --repeat-delay 200 --repeat-interval 30 -- shalec node -f west",
    "wm --unbind super+w;s",
    "overview open --mode expose --filter current-app --layout grid --reverse --action node",
    "scratchpad toggle term",
    "lua gap 12 -f",
    "subscribe node_focus node_add --json",
};

static const char *const selectors[] = {
    "focused.local.!floating.window",
    "~hidden",
    "0x2",
    "biggest.tiled.leaf.!urgent",
    "west.local",
    "eDP-1/web",
    "focused/^2",
    "^1/^2",
    "prev/main.local",
    "DEL:U2720Q:1",
    "last.marked",
    "newest.sticky.locked",
};

static const char *const documents[] = {
    "{\"version\": 2, \"type\": \"state\", \"tree\": {\"root\": null, \"focused\": false},\n"
    " \"config\": {\"global\": {\"border_width\": \"2\"}, \"desktops\": {\"DP-1/web\": {}}},\n"
    " \"rules\": [{\"pattern\": \"fire\\\"fox\\u00e9\\ud83d\\ude00\", \"options\": \"a=b\\n\"}],\n"
    " \"numbers\": [0, -1.5e+3, 12, 0.25, 1E-2], \"flags\": [true, false, null, []]}",
};

/* What an insert puts before and after a part of the input. */
static const char *const wraps[][2] = {
    {"[", "]"}, {"{\"a\":", "}"}, {"\"", "\""},	   {"\\", "\\"}, {"\\ud83d", ""},
    {".", "."}, {".!", ".leaf"},  {"^", "/"},	   {"/", "/"},	 {" ", " "},
    {" -", ""}, {"~", ""},	  {"9", "e99999"}, {"0x", ""},	 {"\xc3", "\xa9"},
};

struct input {
	char text[MAX_INPUT + 1];
	size_t len;
};

static uint32_t rng_state = 20;

static size_t rnd(size_t below) {
	rng_state = rng_state * 1664525U + 1013904223U;
	return (rng_state >> 8) % below;
}

/* Puts n copies of what at pos; an insert that does not fit is dropped. */
static void insert(struct input *in, size_t pos, const char *what, size_t len, size_t n) {
	if (in->len + len * n > MAX_INPUT) {
		return;
	}
	memmove(in->text + pos + len * n, in->text + pos, in->len - pos);
	for (size_t i = 0; i < n; i++) {
		memcpy(in->text + pos + i * len, what, len);
	}
	in->len += len * n;
}

static void mutate(struct input *in) {
	size_t from = rnd(in->len + 1);
	size_t len = rnd(in->len - from + 1);
	size_t n = 1;
	if (rnd(2) == 0) {
		n += rnd(200);
	}
	char part[MAX_INPUT];
	switch (rnd(4)) {
	case 0: /* change */
		if (from < in->len) {
			in->text[from] = (char)rnd(256);
		}
		break;
	case 1: /* repeat */
		memcpy(part, in->text + from, len);
		insert(in, from, part, len, n);
		break;
	case 2: /* cut */
		memmove(in->text + from, in->text + from + len, in->len - from - len);
		in->len -= len;
		break;
	default: { /* nest */
		const char *const *wrap = wraps[rnd(sizeof(wraps) / sizeof(wraps[0]))];
		insert(in, from + len, wrap[1], strlen(wrap[1]), n);
		insert(in, from, wrap[0], strlen(wrap[0]), n);
		break;
	}
	}
}

static void check(bool ok, const char *err, const char *what, int round) {
	if (!ok) {
		fprintf(stderr, "FAIL %s, round %d: %s\n", what, round, err);
		failures++;
	}
}

/* Splits text as the server splits a payload, from memory of the exact size. */
static bool parse_command(const char *text, size_t len, struct ipc_command *cmd, char *err,
			  size_t errlen) {
	char *payload = malloc(len + 1);
	for (size_t i = 0; i < len; i++) {
		payload[i] = text[i];
		if (text[i] == ' ') {
			payload[i] = '\0';
		}
	}
	payload[len] = '\0';
	int argc = 0;
	for (size_t i = 0; i <= len && argc < IPC_MAX_ARGV; i += strlen(payload + i) + 1) {
		argc++;
	}
	char **argv = (char **)malloc((size_t)argc * sizeof(*argv));
	char *p = payload;
	for (int i = 0; i < argc; i++) {
		argv[i] = p;
		p += strlen(p) + 1;
	}
	err[0] = '\0';
	bool ok = ipc_parse(argc, argv, cmd, err, errlen);
	free((void *)argv);
	free(payload);
	return ok;
}

static bool run_command(const struct input *in, char *err, size_t errlen) {
	struct ipc_command cmd;
	return parse_command(in->text, in->len, &cmd, err, errlen);
}

static struct shale_server server;
static struct shale_node left, right, root;

/* Two tiled windows, "main" on screen and "web" behind it, on eDP-1. */
static void setup_server(void) {
	wl_list_init(&server.floating.entries);
	wl_list_init(&server.outputs);
	shale_config_init(&server);
	shale_monitor_profile_store_init(&server);
	shale_workspace_group_store_init(&server);
	shale_scratchpad_init(&server);
	shale_monitor_init_single(&server);
	snprintf(server.mon->name, sizeof(server.mon->name), "eDP-1");
	snprintf(server.mon->desk->name, sizeof(server.mon->desk->name), "main");
	shale_monitor_add_desktop(&server, server.mon, "web");
	root = (struct shale_node){.id = 1,
				   .split_ratio = 0.5,
				   .rectangle = {0, 0, 200, 100},
				   .first_child = &left,
				   .second_child = &right};
	left = (struct shale_node){.id = 2, .rectangle = {0, 0, 100, 100}, .parent = &root};
	right = (struct shale_node){.id = 3, .rectangle = {100, 0, 100, 100}, .parent = &root};
	server.mon->desk->root = &root;
	server.mon->desk->focus = &left;
}

static bool run_selector(const struct input *in, char *err, size_t errlen) {
	char text[MAX_INPUT + 16];
	int len = snprintf(text, sizeof(text), "query -T -n %.*s", (int)in->len, in->text);
	struct ipc_command cmd;
	if (!parse_command(text, (size_t)len, &cmd, err, errlen)) {
		return false;
	}
	ipc_selector_resolve_node(&server, &cmd.u.query.n_sel);
	ipc_selector_resolve_desktop_ptr(&server, &cmd.u.query.n_sel);
	ipc_selector_resolve_monitor_ptr(&server, &cmd.u.query.n_sel);
	return true;
}

static bool run_json(const struct input *in, char *err, size_t errlen) {
	char *text = malloc(in->len + 1);
	memcpy(text, in->text, in->len);
	text[in->len] = '\0';
	struct json_value *v = json_parse(text, err, errlen);
	free(text);
	json_free(v);
	return v != NULL;
}

static const struct {
	const char *name;
	bool (*run)(const struct input *in, char *err, size_t errlen);
	const char *const *seeds;
	size_t seed_count;
} parsers[] = {
    {"command", run_command, commands, sizeof(commands) / sizeof(commands[0])},
    {"selector", run_selector, selectors, sizeof(selectors) / sizeof(selectors[0])},
    {"json", run_json, documents, sizeof(documents) / sizeof(documents[0])},
};
#define PARSERS (sizeof(parsers) / sizeof(parsers[0]))

static struct input seed_input(const char *seed) {
	struct input in = {.len = strlen(seed)};
	memcpy(in.text, seed, in.len);
	return in;
}

int main(void) {
	char err[256];
	setup_server();
	/* A seed that the parser refuses tests nothing behind the refusal. */
	for (size_t p = 0; p < PARSERS; p++) {
		for (size_t i = 0; i < parsers[p].seed_count; i++) {
			struct input in = seed_input(parsers[p].seeds[i]);
			check(parsers[p].run(&in, err, sizeof(err)), err, parsers[p].seeds[i], -1);
		}
	}

	/* shale-bf9.6: this many brackets overran the stack. */
	char *deep = malloc(300001);
	memset(deep, '[', 300000);
	deep[300000] = '\0';
	check(json_parse(deep, err, sizeof(err)) == NULL, "accepted", "300000 brackets", -1);
	free(deep);

	size_t accepted[PARSERS] = {0};
	for (int round = 0; round < ROUNDS; round++) {
		size_t p = rnd(PARSERS);
		struct input in = seed_input(parsers[p].seeds[rnd(parsers[p].seed_count)]);
		for (size_t n = 1 + rnd(4); n > 0; n--) {
			mutate(&in);
		}
		if (parsers[p].run(&in, err, sizeof(err))) {
			accepted[p]++;
		} else {
			check(err[0] != '\0', "refused without a reason", parsers[p].name, round);
		}
	}
	for (size_t p = 0; p < PARSERS; p++) {
		printf("%s: %zu damaged inputs accepted\n", parsers[p].name, accepted[p]);
	}
	return failures != 0;
}
