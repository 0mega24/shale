// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_IPC_JSON_PARSE_H
#define SHALE_IPC_JSON_PARSE_H

#include <stdbool.h>
#include <stddef.h>

enum json_type {
	JSON_NULL,
	JSON_BOOL,
	JSON_NUMBER,
	JSON_STRING,
	JSON_ARRAY,
	JSON_OBJECT,
};

struct json_value {
	enum json_type type;
	bool boolean;
	double number;
	char *string;		   /* JSON_STRING */
	struct json_value **items; /* JSON_ARRAY or JSON_OBJECT */
	size_t count;		   /* JSON_ARRAY or JSON_OBJECT */
	char **keys;		   /* JSON_OBJECT, parallel to items */
};

/* The caller frees the parsed root with json_free(); getters borrow it. */
struct json_value *json_parse(const char *text, char *err, size_t errlen);
void json_free(struct json_value *v);

const struct json_value *json_object_get(const struct json_value *v, const char *key);
const char *json_object_get_string(const struct json_value *v, const char *key);

#endif
