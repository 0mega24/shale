#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "expand.h"

#define MAX_GROUPS 4
#define MAX_ALTS 32
#define MAX_LINES 8192

struct brace_group {
	size_t start, end; /* byte span in the original string, end exclusive */
	char alts[MAX_ALTS][256];
	int count;
};

static void warn(void (*fn)(const char *, void *), void *ud, const char *fmt, ...) {
	char buf[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (fn != NULL) {
		fn(buf, ud);
	} else {
		fprintf(stderr, "shale-hkd: %s\n", buf);
	}
}

void hkd_list_init(struct hkd_binding_list *list) {
	list->items = NULL;
	list->count = 0;
	list->cap = 0;
}

void hkd_list_free(struct hkd_binding_list *list) {
	free(list->items);
	list->items = NULL;
	list->count = 0;
	list->cap = 0;
}

static void hkd_list_add(struct hkd_binding_list *list, const char *combo, const char *command) {
	if (list->count >= list->cap) {
		list->cap = list->cap ? list->cap * 2 : 8;
		list->items = realloc(list->items, (size_t)list->cap * sizeof(*list->items));
	}
	struct hkd_binding *b = &list->items[list->count++];
	snprintf(b->combo, sizeof(b->combo), "%s", combo);
	snprintf(b->command, sizeof(b->command), "%s", command);
}

static bool try_numeric_range(const char *s, struct brace_group *g) {
	const char *dash = strchr(s, '-');
	if (dash == NULL || dash == s || *(dash + 1) == '\0') {
		return false;
	}
	if (strchr(dash + 1, '-') != NULL) {
		return false;
	}
	for (const char *p = s; p < dash; p++) {
		if (!isdigit((unsigned char)*p)) {
			return false;
		}
	}
	for (const char *p = dash + 1; *p != '\0'; p++) {
		if (!isdigit((unsigned char)*p)) {
			return false;
		}
	}
	/* appends to g->count: a range can be one segment among others, e.g. "1-9,0" */
	int a = atoi(s);
	int b = atoi(dash + 1);
	if (a <= b) {
		for (int v = a; v <= b && g->count < MAX_ALTS; v++) {
			snprintf(g->alts[g->count++], 256, "%d", v);
		}
	} else {
		for (int v = a; v >= b && g->count < MAX_ALTS; v--) {
			snprintf(g->alts[g->count++], 256, "%d", v);
		}
	}
	return true;
}

static bool try_alpha_range(const char *s, struct brace_group *g) {
	if (strlen(s) != 3 || s[1] != '-') {
		return false;
	}
	if (!isalpha((unsigned char)s[0]) || !isalpha((unsigned char)s[2])) {
		return false;
	}
	char a = s[0], b = s[2];
	if (a <= b) {
		for (char c = a; c <= b && g->count < MAX_ALTS; c++) {
			g->alts[g->count][0] = c;
			g->alts[g->count][1] = '\0';
			g->count++;
		}
	} else {
		for (char c = a; c >= b && g->count < MAX_ALTS; c--) {
			g->alts[g->count][0] = c;
			g->alts[g->count][1] = '\0';
			g->count++;
		}
	}
	return true;
}

/* Manual comma split: strtok would collapse ",," and drop the empty alt in "{,shift + }". */
static void parse_group_content(const char *s, struct brace_group *g) {
	g->count = 0;
	const char *start = s;
	while (true) {
		const char *comma = strchr(start, ',');
		size_t len = comma != NULL ? (size_t)(comma - start) : strlen(start);

		char seg[256];
		size_t copy_len = len < sizeof(seg) - 1 ? len : sizeof(seg) - 1;
		memcpy(seg, start, copy_len);
		seg[copy_len] = '\0';

		if (!try_numeric_range(seg, g) && !try_alpha_range(seg, g) && g->count < MAX_ALTS) {
			if (strcmp(seg, "_") == 0) {
				g->alts[g->count][0] = '\0';
			} else {
				snprintf(g->alts[g->count], 256, "%s", seg);
			}
			g->count++;
		}

		if (comma == NULL) {
			break;
		}
		start = comma + 1;
	}
}

static bool find_groups(const char *s, struct brace_group *groups, int *out_count,
		void (*warnfn)(const char *, void *), void *ud) {
	int n = 0;
	const char *p = s;
	while ((p = strchr(p, '{')) != NULL) {
		const char *close = strchr(p, '}');
		if (close == NULL) {
			warn(warnfn, ud, "unmatched '{' in '%s'", s);
			return false;
		}
		if (n >= MAX_GROUPS) {
			warn(warnfn, ud, "too many brace groups (max %d) in '%s'", MAX_GROUPS, s);
			return false;
		}

		char content[1024];
		size_t len = (size_t)(close - p - 1);
		if (len >= sizeof(content)) {
			len = sizeof(content) - 1;
		}
		memcpy(content, p + 1, len);
		content[len] = '\0';

		struct brace_group *g = &groups[n];
		g->start = (size_t)(p - s);
		g->end = (size_t)(close - s + 1);
		parse_group_content(content, g);
		n++;
		p = close + 1;
	}
	*out_count = n;
	return true;
}

static void bounded_append(char *dst, size_t dstcap, const char *src, size_t n) {
	size_t cur = strlen(dst);
	size_t avail = dstcap > cur + 1 ? dstcap - cur - 1 : 0;
	size_t copy = n < avail ? n : avail;
	memcpy(dst + cur, src, copy);
	dst[cur + copy] = '\0';
}

static void substitute(const char *s, struct brace_group *groups, int ngroups, const int *idx,
		char *out, size_t outlen) {
	out[0] = '\0';
	size_t pos = 0;
	size_t slen = strlen(s);
	for (int i = 0; i < ngroups; i++) {
		bounded_append(out, outlen, s + pos, groups[i].start - pos);
		bounded_append(out, outlen, groups[i].alts[idx[i]], strlen(groups[i].alts[idx[i]]));
		pos = groups[i].end;
	}
	bounded_append(out, outlen, s + pos, slen - pos);
}

/* Normalizes a raw hotkey chain into the compositor's canonical wire grammar (no whitespace). */
static bool build_combo(const char *raw, char *out, size_t outlen,
		void (*warnfn)(const char *, void *), void *ud) {
	out[0] = '\0';
	const char *p = raw;
	while (*p != '\0') {
		while (isspace((unsigned char)*p)) {
			p++;
		}
		if (*p == '\0') {
			break;
		}

		const char *chord_start = p;
		while (*p != '\0' && *p != ';' && *p != ':') {
			p++;
		}
		char sep = *p;
		size_t chord_len = (size_t)(p - chord_start);
		char chord_raw[256];
		size_t cl = chord_len < 255 ? chord_len : 255;
		memcpy(chord_raw, chord_start, cl);
		chord_raw[cl] = '\0';
		while (cl > 0 && isspace((unsigned char)chord_raw[cl - 1])) {
			chord_raw[--cl] = '\0';
		}

		char *cursor = chord_raw;
		char prefix[3] = "";
		int prefix_len = 0;
		while ((*cursor == '~' || *cursor == '@') && prefix_len < 2) {
			prefix[prefix_len++] = *cursor;
			cursor++;
		}
		prefix[prefix_len] = '\0';
		while (isspace((unsigned char)*cursor)) {
			cursor++;
		}

		char normalized[256] = "";
		char tmp[256];
		snprintf(tmp, sizeof(tmp), "%s", cursor);
		char *save = NULL;
		bool first_tok = true;
		for (char *tok = strtok_r(tmp, "+", &save); tok != NULL; tok = strtok_r(NULL, "+", &save)) {
			while (isspace((unsigned char)*tok)) {
				tok++;
			}
			size_t tl = strlen(tok);
			while (tl > 0 && isspace((unsigned char)tok[tl - 1])) {
				tok[--tl] = '\0';
			}
			if (tl == 0) {
				continue;
			}
			if (!first_tok) {
				strncat(normalized, "+", sizeof(normalized) - strlen(normalized) - 1);
			}
			strncat(normalized, tok, sizeof(normalized) - strlen(normalized) - 1);
			first_tok = false;
		}
		if (normalized[0] == '\0') {
			warn(warnfn, ud, "empty chord in hotkey '%s'", raw);
			return false;
		}

		strncat(out, prefix, outlen - strlen(out) - 1);
		strncat(out, normalized, outlen - strlen(out) - 1);
		if (sep != '\0') {
			char sepstr[2] = {sep, '\0'};
			strncat(out, sepstr, outlen - strlen(out) - 1);
			p++;
		}
	}
	if (out[0] == '\0') {
		warn(warnfn, ud, "empty hotkey");
		return false;
	}
	return true;
}

static void expand_block(const char *hotkey_line, const char *command_text,
		struct hkd_binding_list *out, void (*warnfn)(const char *, void *), void *ud) {
	struct brace_group key_groups[MAX_GROUPS], cmd_groups[MAX_GROUPS];
	int key_n = 0, cmd_n = 0;
	if (!find_groups(hotkey_line, key_groups, &key_n, warnfn, ud)) {
		return;
	}
	if (!find_groups(command_text, cmd_groups, &cmd_n, warnfn, ud)) {
		return;
	}
	if (key_n != cmd_n) {
		warn(warnfn, ud, "hotkey '%s' has %d brace group(s) but its command has %d",
			hotkey_line, key_n, cmd_n);
		return;
	}

	/* group i pairs positionally with its counterpart on the other side, but
	 * different-sized groups on the same line combine as a cartesian product */
	int total = 1;
	for (int i = 0; i < key_n; i++) {
		if (key_groups[i].count != cmd_groups[i].count) {
			warn(warnfn, ud,
				"hotkey '%s': brace group %d has %d alternative(s) but the command has %d",
				hotkey_line, i, key_groups[i].count, cmd_groups[i].count);
			return;
		}
		total *= key_groups[i].count;
	}

	int idx[MAX_GROUPS] = {0};
	for (int n = 0; n < total; n++) {
		char hotkey_expanded[512];
		char command_expanded[2048];
		substitute(hotkey_line, key_groups, key_n, idx, hotkey_expanded, sizeof(hotkey_expanded));
		substitute(command_text, cmd_groups, cmd_n, idx, command_expanded, sizeof(command_expanded));

		char combo[256];
		if (build_combo(hotkey_expanded, combo, sizeof(combo), warnfn, ud)) {
			hkd_list_add(out, combo, command_expanded);
		}

		for (int i = key_n - 1; i >= 0; i--) {
			idx[i]++;
			if (idx[i] < key_groups[i].count) {
				break;
			}
			idx[i] = 0;
		}
	}
}

static bool is_blank(const char *line) {
	for (const char *p = line; *p != '\0'; p++) {
		if (!isspace((unsigned char)*p)) {
			return false;
		}
	}
	return true;
}

static int split_lines(char *content, char **lines, int max_lines) {
	int n = 0;
	char *p = content;
	while (n < max_lines) {
		lines[n++] = p;
		char *nl = strchr(p, '\n');
		if (nl == NULL) {
			break;
		}
		*nl = '\0';
		p = nl + 1;
	}
	return n;
}

void hkd_parse(const char *content, struct hkd_binding_list *out,
		void (*warnfn)(const char *, void *), void *ud) {
	char *copy = strdup(content);
	char **lines = calloc(MAX_LINES, sizeof(*lines));
	int nlines = split_lines(copy, lines, MAX_LINES);

	int i = 0;
	while (i < nlines) {
		char *line = lines[i];
		if (is_blank(line) || line[0] == '#') {
			i++;
			continue;
		}
		if (isspace((unsigned char)line[0])) {
			/* stray indented line with no preceding hotkey line */
			i++;
			continue;
		}

		char *hotkey = line;
		i++;

		char command[2048] = "";
		bool any_cmd = false;
		while (i < nlines && lines[i][0] != '\0' && isspace((unsigned char)lines[i][0])) {
			char *cmd_line = lines[i];
			while (isspace((unsigned char)*cmd_line)) {
				cmd_line++;
			}
			if (any_cmd) {
				strncat(command, "\n", sizeof(command) - strlen(command) - 1);
			}
			strncat(command, cmd_line, sizeof(command) - strlen(command) - 1);
			any_cmd = true;
			i++;
		}

		if (!any_cmd) {
			warn(warnfn, ud, "hotkey '%s' has no command, skipping", hotkey);
			continue;
		}

		expand_block(hotkey, command, out, warnfn, ud);
	}

	free(lines);
	free(copy);
}
