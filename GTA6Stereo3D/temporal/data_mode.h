#pragma once
#include "camera_protocol.h"
#include "runtime.h"
/* Idempotent commands: mode 0=off, 1=data+camera, 2=camera only. */
struct g6d_mailbox { uint64_t guard;struct g6d_request request; };
struct g6d_publication { uint64_t guard;struct g6d_status status; };
extern struct g6d_mailbox g6d_incoming;
extern struct g6d_publication g6d_outgoing;
void g6d_tick(struct g6t_runtime*,uint64_t session,uint64_t encoded,unsigned ready,unsigned error);
