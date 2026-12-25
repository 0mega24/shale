// SPDX-License-Identifier: BSD-2-Clause
#include <string.h>

#include "internal.h"
#include "base/log.h"

/* With ASan each add to a small table moves the rows, so it finds a pointer that is held over one.
 */
static bool moves_always(const struct shale_table *table) {
#ifdef __SANITIZE_ADDRESS__
	return table->count < 1024;
#else
	(void)table;
	return false;
#endif
}

static void *row_at(const struct shale_table *table, uint32_t row) {
	return (char *)table->rows + row * table->row_size;
}

static shale_id id_at(const struct shale_table *table, uint32_t row) {
	return *(const shale_id *)row_at(table, row);
}

bool shale_table_has_room(const struct shale_table *table, uint32_t rows) {
	uint32_t room = SHALE_ROWS_MAX - table->count;
	for (uint32_t row = 0; row < table->count && room < rows; row++) {
		room += id_at(table, row) == 0;
	}
	return room >= rows;
}

void *shale_table_add(struct shale_table *table) {
	uint32_t row = table->first_free;
	while (row < table->count && id_at(table, row) != 0) {
		row++;
	}
	if (row == SHALE_ROWS_MAX) {
		return NULL;
	}
	if (row == table->capacity || moves_always(table)) {
		uint32_t capacity = table->capacity;
		if (row == capacity) {
			capacity = capacity == 0 ? 16 : capacity * 2;
		}
		table->rows = shale_xrealloc(table->rows, capacity * table->row_size);
		table->generations =
		    shale_xrealloc(table->generations, capacity * sizeof(*table->generations));
		memset(table->generations + table->capacity, 0,
		       (capacity - table->capacity) * sizeof(*table->generations));
		table->capacity = capacity;
	}
	if (row == table->count) {
		table->count++;
	}
	table->first_free = row + 1;
	uint16_t last = SHALE_ROW_REUSES_MAX;
	table->generations[row] =
	    table->generations[row] == last ? 1 : (uint16_t)(table->generations[row] + 1);
	void *added = row_at(table, row);
	memset(added, 0, table->row_size);
	*(shale_id *)added = table->kind | (shale_id)table->generations[row] << 16 | row;
	return added;
}

void shale_table_remove(struct shale_table *table, shale_id id) {
	void *row = shale_table_find(table, id);
	if (row != NULL) {
		memset(row, 0, table->row_size);
		if (shale_id_row(id) < table->first_free) {
			table->first_free = shale_id_row(id);
		}
	}
}
