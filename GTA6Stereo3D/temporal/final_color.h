#pragma once
#include <stdint.h>
#define G6F_COUNT 5
struct g6f_state {
    uint64_t scratch;
    uint64_t original[G6F_COUNT],code[G6F_COUNT],owned[G6F_COUNT],draws[G6F_COUNT];
    uint32_t rejected,ready;
};
// Rewrites only the validated native PS register-table reference in this DCB.
// Own immutable tables/code survive queued GPU execution; source roots stay native.
void g6f_link(struct g6f_state*,uint64_t scratch,uint64_t commands,uint32_t words,int native,uint32_t* ui);
