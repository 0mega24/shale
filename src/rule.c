#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shale.h"

void shale_rule_init(struct shale_server *server) {
	wl_list_init(&server->rules.rules);
	server->rules.next_index = 1;
}

uint32_t shale_rule_add(struct shale_server *server, const char *pattern, const char *options) {
	struct shale_rule *rule = calloc(1, sizeof(*rule));
	rule->index = server->rules.next_index++;
	snprintf(rule->pattern, sizeof(rule->pattern), "%s", pattern);
	snprintf(rule->options, sizeof(rule->options), "%s", options != NULL ? options : "");
	wl_list_insert(server->rules.rules.prev, &rule->link);
	return rule->index;
}

bool shale_rule_remove(struct shale_server *server, uint32_t index) {
	struct shale_rule *rule;
	wl_list_for_each(rule, &server->rules.rules, link) {
		if (rule->index == index) {
			wl_list_remove(&rule->link);
			free(rule);
			return true;
		}
	}
	return false;
}

void shale_rule_remove_all(struct shale_server *server) {
	struct shale_rule *rule, *tmp;
	wl_list_for_each_safe(rule, tmp, &server->rules.rules, link) {
		wl_list_remove(&rule->link);
		free(rule);
	}
}
