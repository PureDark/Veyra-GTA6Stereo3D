#pragma once
/* Complete instruction boundaries from the supported native executable.
 * Private RX entries are uploaded before any of these sites are published. */
#if defined(G6_ENABLE_WEAPON_AIM) || defined(G6_ENABLE_BVH_QUERY) || defined(G6_ENABLE_VRIK)
#define G6_ENABLE_EXTENSION_HOOKS 1
static const struct history_entry extension_entries[]={
#ifdef G6_ENABLE_VRIK
    {108479571,108479588,SYMBOL_g6v_alternate_palette_entry,
     (const unsigned char*)"\x4c\x8d\x73\x40\x41\xb9\x01\x00\x00\x00\x41\x56\xe8\x1c\x00\xf8\xff",17,0,0},
#endif
#ifdef G6_ENABLE_WEAPON_AIM
    {141009019,141009033,SYMBOL_g6w_aim_entry,
     (const unsigned char*)"\xc5\xe0\x59\xd3\xc4\xe3\x69\x0c\xc9\x08\xc5\xf3\x7c\xc9",14,0,1},
#endif
#ifdef G6_ENABLE_BVH_QUERY
    {0x3aa3dd4,0x3aa3de5,SYMBOL_g6n_bvh_query_direct_hook,
     (const unsigned char*)"\xb9\x01\x00\x00\x00\xc6\x83\x24\x21\x01\x00\x01\xe8\x9b\xcd\x27\xfd",17,0,0},
    {0x3aa3e57,0x3aa3e68,SYMBOL_g6n_bvh_query_indirect_hook,
     (const unsigned char*)"\x48\x89\xdf\x31\xd2\xc6\x83\x24\x21\x01\x00\x01\xe8\x48\xfe\x27\xfd",17,0,0},
#endif
};
#define G6_EXTENSION_COUNT (sizeof(extension_entries)/sizeof(extension_entries[0]))
#endif
