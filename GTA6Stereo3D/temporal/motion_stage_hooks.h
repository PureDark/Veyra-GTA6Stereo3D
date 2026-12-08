#pragma once
#include "gi_probe_scope_entries.h"
#include "gi_screen_scope_entries.h"

/* Fixed graphics-command recording points. The callback must not wait for a
   different CPU recorder in this graph; native workers record in parallel. */
enum { G6MS_EARLY=0, G6MS_RESTORE=1, G6MS_LATE=2 };
int g6n_motion_stage(unsigned stage,void* context);
void g6n_motion_stage_early(void);
void g6n_motion_stage_restore(void);
void g6n_motion_stage_late(void);

/* Every complete displaced instruction is validated before installation.
   Entry uses the existing 12-byte movabs RAX/jmp. RAX lifetime evidence and
   the original alpha calls / post-haze TLS read are checked offline. */
#define G6MS_ENTRIES(X) \
 X(0,"motion-early",g6n_motion_probe_hook,G6PQ_ENTRY_ADDRESS,G6PQ_RESUME_ADDRESS,G6PQ_ENTRY_BYTES) \
 X(1,"motion-restore",g6n_motion_stage_restore,0x160b7acull,0x160b7b9ull,"\x0f\xb6\xf9\xe8\x2c\x84\xe6\x01\xe8\x47\xc0\x72\xff") \
 X(2,"motion-late",g6n_motion_stage_late,0x3c3bea0ull,0x3c3beaeull,"\x64\x48\x8b\x04\x25\x00\x00\x00\x00\xbe\x0f\x00\x00\x00") \
 X(3,"gi-screen-camera",g6n_gi_screen_hook,G6GS_ENTRY_ADDRESS,G6GS_RESUME_ADDRESS,G6GS_ENTRY_BYTES)
