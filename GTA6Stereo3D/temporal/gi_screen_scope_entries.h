#ifndef G6_GI_SCREEN_SCOPE_ENTRIES_H
#define G6_GI_SCREEN_SCOPE_ENTRIES_H
/* Only GI29/30's direct dispatch. RAX is dead: D20B8D pushes it as stack
   padding, D20BCF overwrites it before use, and D20C65 drops the padding. */
#define G6GS_ENTRY_ADDRESS 0x6707aecull
#define G6GS_RESUME_ADDRESS 0x6707afbull
#define G6GS_ENTRY_BYTES "\x41\x0f\xaf\xf5\xc1\xe6\x07\xc1\xee\x05\xe8\x85\x90\x61\xfa"
void g6n_gi_screen_hook(void);
#endif
