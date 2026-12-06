#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc/json_parse.h"
#include "ipc.h"

/* Control characters that a title, rule or desktop name may carry. */
static const char ctl[] = "a\x01"
			  "b\x1f"
			  "c\td\ne";

static bool is_ctl(const char *s) { return s != NULL && strcmp(s, ctl) == 0; }

/* The text parses as JSON: the wm -l loader is strict. */
static struct json_value *parse_or_die(const char *text) {
	char err[256];
	struct json_value *root = json_parse(text, err, sizeof(err));
	if (root == NULL) {
		fprintf(stderr, "json_parse: %s\n", err);
	}
	assert(root != NULL);
	return root;
}

/* shale-stp: an event string with control characters is valid JSON. */
static void event_escapes_control_characters(void) {
	struct shale_event event = {.type = EVENT_IDLE_STATE};
	snprintf(event.str_val, sizeof(event.str_val), "%s", ctl);
	char *json = ipc_json_event(&event);
	struct json_value *root = parse_or_die(json);
	assert(is_ctl(json_object_get_string(root, "state")));
	json_free(root);
	free(json);
}

/* shale-stp: a state dump with a control character in a rule loads back. */
static void state_dump_escapes_control_characters(void) {
	struct shale_server server = {0};
	shale_config_init(&server);
	wl_list_init(&server.floating.entries);
	wl_list_init(&server.ipc.connections);
	shale_scratchpad_init(&server);
	shale_monitor_init_single(&server);
	shale_rule_init(&server);
	wl_list_init(&server.hkd.bindings);
	shale_rule_add(&server, ctl, "state=floating");
	char *dump = shale_wm_dump_state(&server);
	struct json_value *root = parse_or_die(dump);
	const struct json_value *rules = json_object_get(root, "rules");
	assert(rules != NULL && rules->type == JSON_ARRAY && rules->count == 1);
	assert(is_ctl(json_object_get_string(rules->items[0], "pattern")));
	json_free(root);
	free(dump);
	shale_rule_remove_all(&server);
	for (struct shale_monitor *m = server.mon_head, *next; m != NULL; m = next) {
		next = m->next;
		for (struct shale_desktop *d = m->desk_head, *dnext; d != NULL; d = dnext) {
			dnext = d->next;
			free(d);
		}
		free(m);
	}
	shale_config_finish(&server);
}

int main(void) {
	event_escapes_control_characters();
	state_dump_escapes_control_characters();
	printf("ipc_json: all passed\n");
	return 0;
}
