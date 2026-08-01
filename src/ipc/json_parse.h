#ifndef SHALE_IPC_JSON_PARSE_H
#define SHALE_IPC_JSON_PARSE_H

#include <stdbool.h>
#include <stddef.h>

/*
 * Minimal recursive-descent JSON parser. Only used to read back shale's own
 * `wm --dump-state` output for `wm --load-state`; not a general-purpose
 * JSON library (no streaming, no comments, no bignum handling beyond
 * double precision).
 */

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
	struct json_value **items; /* JSON_ARRAY */
	size_t count;		   /* JSON_ARRAY / JSON_OBJECT */
	char **keys;		   /* JSON_OBJECT, parallel to items */
};

/* Returns NULL and fills err on failure. Caller must json_free() the result. */
struct json_value *json_parse(const char *text, char *err, size_t errlen);
void json_free(struct json_value *v);

/* NULL if key not present or v is not an object. */
const struct json_value *json_object_get(const struct json_value *v,
					 const char *key);
/* NULL (not "") if key missing or value isn't a JSON string. */
const char *json_object_get_string(const struct json_value *v, const char *key);

#endif
