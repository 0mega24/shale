// SPDX-License-Identifier: BSD-2-Clause
/* IPC wire limits and byte order (docs/ipc.md §2), shared by shale and shalec. */
#ifndef SHALE_IPC_WIRE_H
#define SHALE_IPC_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IPC_MAX_MESSAGE_SIZE ((size_t)1024 * 1024)
#define IPC_MAX_ARGV 64

bool ipc_is_valid_utf8(const uint8_t *buf, size_t len);

static inline uint32_t ipc_get_le32(const unsigned char b[4]) {
	return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static inline void ipc_put_le32(unsigned char b[4], uint32_t v) {
	b[0] = (unsigned char)v;
	b[1] = (unsigned char)(v >> 8);
	b[2] = (unsigned char)(v >> 16);
	b[3] = (unsigned char)(v >> 24);
}

#endif
