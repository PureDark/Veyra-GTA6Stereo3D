#pragma once
#ifndef G6_ENABLE_SHADOW_HISTORY
#define G6_ENABLE_SHADOW_HISTORY 0
#endif
#if G6_ENABLE_SHADOW_HISTORY
#define G6SH_ENTRIES(X) \
 X(1,"shadow-allocate-begin",g6n_shadow_alloc_begin,0x332df4aull,0x332df5aull,"\x4c\x8b\x25\xdf\x98\x23\x09\x4d\x85\xe4\x0f\x84\x47\x11\x00\x00") \
 X(2,"shadow-allocate-end",g6n_shadow_alloc_end,0x332f0a1ull,0x332f0b1ull,"\x8b\x7b\x4c\x8b\xb3\x34\x01\x00\x00\x48\x8d\x15\x47\x6b\xf5\x08") \
 X(3,"shadow-release",g6n_shadow_release,0x68e38e3ull,0x68e38f2ull,"\x4c\x8b\x25\x46\x3f\xc8\x05\x4d\x8b\xb4\x24\xf8\x02\x00\x00") \
 X(4,"shadow-constant-upload",g6n_shadow_upload_entry,0x66a5d7ull,0x66a5e4ull,"\xe8\x24\x03\x00\x00\x41\x0f\xb7\x87\x82\x03\x00\x00") \
 X(5,"shadow-depth-done",g6n_shadow_depth_done,0x3aab8e1ull,0x3aab8efull,"\x48\x83\xc4\x10\x48\x8b\x83\xe8\x02\x00\x00\x48\x85\xc0") \
 X(6,"local-shadow-allocate-begin",g6n_local_alloc_begin,0x45ff2e1ull,0x45ff2f5ull,"\x83\x7b\x0c\x00\xb8\x4e\x00\x50\x00\x4c\x89\x3d\x1f\xb9\x7a\x07\x41\x0f\x45\xc6") \
 X(7,"local-shadow-allocate-end",g6n_local_alloc_end,0x46001caull,0x46001d7ull,"\x49\x8b\x04\x24\x48\x3b\x83\xe0\x00\x00\x00\x75\x0f") \
 X(8,"local-shadow-release",g6n_local_release,0x67d0820ull,0x67d082eull,"\x55\x48\x89\xe5\x41\x56\x53\x48\x8b\x1d\xd2\xa2\x5d\x05") \
 X(9,"local-shadow-producer",g6n_local_producer_entry,0x66f6d30ull,0x66f6d3dull,"\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53") \
 X(10,"local-shadow-trace",g6n_local_trace_entry,0xd1b310ull,0xd1b31dull,"\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53")
#else
#define G6SH_ENTRIES(X)
#endif
