// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_BASE_PROCESS_H
#define SHALE_BASE_PROCESS_H

#include "base/geometry.h"

struct shale_server;

/* child.c */
void shale_child_reset_signals(void);
void shale_child_watch(struct shale_server *server, pid_t pid);
void shale_child_reap(struct shale_server *server);
void shale_child_terminate_all(struct shale_server *server);
pid_t shale_spawn_command(struct shale_server *server, const char *cmd);

/* session_environment.c */
bool shale_session_import_environment(void);
void shale_session_start(void);

#endif /* SHALE_BASE_PROCESS_H */
