#include <getopt.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "expand.h"

/* Config-file translator only; key-matching/chain/lock logic lives in src/bindings.c. */

static struct hkd_binding_list current;
static char config_path[1024];

static void print_warning(const char *msg, void *ud) {
	(void)ud;
	fprintf(stderr, "shale-hkd: %s\n", msg);
}

static char *read_file(const char *path) {
	FILE *f = fopen(path, "r");
	if (f == NULL) {
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	long size = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *buf = malloc((size_t)size + 1);
	size_t n = fread(buf, 1, (size_t)size, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

static void resolve_default_path(char *out, size_t outlen) {
	const char *xdg = getenv("XDG_CONFIG_HOME");
	const char *home = getenv("HOME");
	if (xdg != NULL && xdg[0] != '\0') {
		snprintf(out, outlen, "%s/sxhkd/sxhkdrc", xdg);
	} else {
		snprintf(out, outlen, "%s/.config/sxhkd/sxhkdrc", home != NULL ? home : "");
	}
}

static int run_shalec(char **argv) {
	pid_t pid = fork();
	if (pid == 0) {
		execvp("shalec", argv);
		_exit(1);
	}
	int status = 0;
	waitpid(pid, &status, 0);
	return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

static void bind_one(const struct hkd_binding *b) {
	char *argv[] = {
		"shalec", "wm", "--bind", (char *)b->combo, "--", "sh", "-c", (char *)b->command, NULL,
	};
	if (run_shalec(argv) != 0) {
		fprintf(stderr, "shale-hkd: failed to bind '%s'\n", b->combo);
	}
}

static void unbind_one(const char *combo) {
	char *argv[] = {"shalec", "wm", "--unbind", (char *)combo, NULL};
	run_shalec(argv);
}

static bool binding_equal(const struct hkd_binding *a, const struct hkd_binding *b) {
	return strcmp(a->combo, b->combo) == 0 && strcmp(a->command, b->command) == 0;
}

static bool list_contains(const struct hkd_binding_list *list, const struct hkd_binding *b) {
	for (int i = 0; i < list->count; i++) {
		if (binding_equal(&list->items[i], b)) {
			return true;
		}
	}
	return false;
}

static void load_config(bool is_reload) {
	char *content = read_file(config_path);
	if (content == NULL) {
		fprintf(stderr, "shale-hkd: cannot read '%s'\n", config_path);
		return;
	}

	struct hkd_binding_list next;
	hkd_list_init(&next);
	hkd_parse(content, &next, print_warning, NULL);
	free(content);

	if (!is_reload) {
		for (int i = 0; i < next.count; i++) {
			bind_one(&next.items[i]);
		}
	} else {
		/* only touch combos that actually changed */
		for (int i = 0; i < current.count; i++) {
			if (!list_contains(&next, &current.items[i])) {
				unbind_one(current.items[i].combo);
			}
		}
		for (int i = 0; i < next.count; i++) {
			if (!list_contains(&current, &next.items[i])) {
				bind_one(&next.items[i]);
			}
		}
	}

	hkd_list_free(&current);
	current = next;
	fprintf(stderr, "shale-hkd: loaded %d binding(s) from %s\n", current.count, config_path);
}

static volatile sig_atomic_t got_usr1 = 0;

static void handle_usr1(int sig) {
	(void)sig;
	got_usr1 = 1;
}

int main(int argc, char **argv) {
	config_path[0] = '\0';
	int opt;
	while ((opt = getopt(argc, argv, "c:")) != -1) {
		if (opt == 'c') {
			snprintf(config_path, sizeof(config_path), "%s", optarg);
		}
	}
	if (config_path[0] == '\0') {
		resolve_default_path(config_path, sizeof(config_path));
	}

	hkd_list_init(&current);
	load_config(false);

	struct sigaction sa = {0};
	sa.sa_handler = handle_usr1;
	sigaction(SIGUSR1, &sa, NULL);

	while (true) {
		pause();
		if (got_usr1) {
			got_usr1 = 0;
			load_config(true);
		}
	}
	return 0;
}
