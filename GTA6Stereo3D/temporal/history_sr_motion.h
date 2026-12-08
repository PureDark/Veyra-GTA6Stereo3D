#pragma once
#include <stdint.h>
#define G6SM_PROGRAM_COUNT 3
#define G6SM_SCRATCH_BYTES 0x30000u
struct g6sm_program { uint64_t original,owned; uint32_t ready,rejected; };
struct g6sm_state { struct g6sm_program programs[G6SM_PROGRAM_COUNT]; uint32_t ready,rejected; };
int g6sm_prepare(struct g6sm_state*,uint64_t scratch);
uint64_t g6sm_program(const struct g6sm_state*,uint64_t original);
unsigned g6sm_code_bytes(const struct g6sm_state*,uint64_t owned);
