#ifndef G6_GI_PROBE_SCOPE_ENTRIES_H
#define G6_GI_PROBE_SCOPE_ENTRIES_H
/* Replaces the old16B before-only stage0 hook. Do not install both. */
#define G6PQ_ENTRY_ADDRESS 0x67073c2ull
#define G6PQ_RESUME_ADDRESS 0x67073deull
#define G6PQ_ENTRY_BYTES "\x48\x89\xdf\x44\x89\xee\xba\x01\x00\x00\x00\xb9\x01\x00\x00\x00\xc6\x83\x24\x21\x01\x00\x01\xe8\xa2\x97\x61\xfa"
#endif
