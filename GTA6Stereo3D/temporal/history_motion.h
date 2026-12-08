#pragma once
#include <stdint.h>
struct g6hm_parameters {
    uint64_t snapshot;
    float previous_scale[2];
    uint32_t valid;
    float depth_absolute,depth_relative;
    uint32_t reserved0;
    float previous_zw[8];
    uint32_t width,height,pitch,reserved1;
    float current_lens[2],previous_lens[2];
    uint32_t reserved2[8];
};
struct g6hm_program { uint64_t original,owned; uint32_t ready,rejected; };
struct g6hm_state { struct g6hm_program programs[2]; uint32_t ready,rejected; };
_Static_assert(sizeof(struct g6hm_parameters)==128,"GI extension ABI");
/* Direct composed MV: reserved0=1; reserved2 carries GPU tag and generation.
   This only initializes immutable upload data; the shader checks the GPU tag. */
void g6hm_direct_parameters(struct g6hm_parameters*,uint64_t early_tag,uint64_t generation,int valid);
int g6hm_prepare(struct g6hm_state*,uint64_t scratch);
uint64_t g6hm_program(const struct g6hm_state*,uint64_t original);
unsigned g6hm_code_bytes(const struct g6hm_state*,uint64_t owned);
