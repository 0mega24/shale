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

/* The text parses as JSON (the wm -l loader is strict) and the string at key round-trips. */
static void assert_round_trip(const char *text, const char *array, const char *key) {
	char err[256];
	struct json_value *root = json_parse(text, err, sizeof(err));
	if (root == NULL) {
		fprintf(stderr, "json_parse: %s\n", err);
	}
	assert(root != NULL);
	const struct json_value *obj = root;
	if (array != NULL) {
		const struct json_value *items = json_object_get(root, array);
		assert(items != NULL && items->type == JSON_ARRAY && items->count == 1);
		obj = items->items[0];
	}
	const char *got = json_object_get_string(obj, key);
	assert(got != NULL && strcmp(got, ctl) == 0);
	json_free(root);
}

/* shale-stp: an event string with control characters is valid JSON. */
static void event_escapes_control_characters(void) {
	struct shale_event event = {.type = EVENT_IDLE_STATE};
	snprintf(event.str_val, sizeof(event.str_val), "%s", ctl);
	char *json = ipc_json_event(&event);
	assert_round_trip(json, NULL, "state");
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
	assert_round_trip(dump, "rules", "pattern");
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
