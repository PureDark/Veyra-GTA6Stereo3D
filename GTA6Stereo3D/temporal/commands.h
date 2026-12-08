#pragma once
#include <stdint.h>
// MEC packet stream using the repository's gfx1013 Wave64 AGC submission ABI.
// Graphics producer signal + consumer wait are inserted around the ORIGINAL
// SetFlip sequence. No swapchain allocation or hardcoded live addresses here.
unsigned g6t_commands(uint32_t out[512],uint64_t root,uint64_t encode,uint64_t marker,
                      uint64_t producer,uint64_t done,uint32_t ticket,int marker_only);
unsigned g6t_graphics_signal(uint32_t out[8],uint64_t address,uint32_t ticket);
unsigned g6t_graphics_wait(uint32_t out[7],uint64_t address,uint32_t ticket);
