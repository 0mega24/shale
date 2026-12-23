// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>

#include "shale.h"

void shale_history_add(struct shale_server *server, struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	shale_history_remove(server, n);

	struct shale_history *h = shale_xcalloc(1, sizeof(*h));
	h->node = n;
	h->next = server->history;
	h->prev = NULL;
	if (server->history != NULL) {
		server->history->prev = h;
	}
	server->history = h;
}

void shale_history_remove(struct shale_server *server, struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	for (struct shale_history *h = server->history; h != NULL; h = h->next) {
		if (h->node != n) {
			continue;
		}
		if (h == server->history) {
			server->history = h->next;
		} else {
			h->prev->next = h->next;
		}
		if (h->next != NULL) {
			h->next->prev = h->prev;
		}
		free(h);
		return;
	}
}

struct shale_node *shale_history_last_node(struct shale_server *server,
					   struct shale_node *exclude) {
	for (struct shale_history *h = server->history; h != NULL; h = h->next) {
		if (h->node != exclude) {
			return h->node;
		}
	}
	return NULL;
}

void shale_history_for_each(struct shale_server *server,
			    void (*fn)(struct shale_node *n, void *data), void *data) {
	if (fn == NULL) {
		return;
	}
	for (struct shale_history *h = server->history; h != NULL; h = h->next) {
		fn(h->node, data);
	}
}
