#pragma once

// kind, diagnostic tag, symbol, native entry, continuation, displaced bytes.
// Every prefix consists of whole instructions without RIP-relative operands.
// A 12-byte native movabs RAX / jmp RAX patch is sufficient; SR resumes after
// its complete 18-byte prefix, never in the middle of the displaced SUB.
#define G6H_OBSERVE_ENTRIES(X) \
    X(1, "advance", g6n_history_advance, 0x189af40ull, 0x189af4cull, \
      "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54") \
    X(2, "render", g6n_history_render, 0x3a9e590ull, 0x3a9e59cull, \
      "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54") \
    X(3, "sr-constants", g6n_history_sr, 0x672bc00ull, 0x672bc12ull, \
      "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x54\x53\x48\x81\xec\x70\x04\x00\x00") \
    X(4, "gi-constants", g6n_history_gi, 0x6704050ull, 0x670405cull, \
      "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54")

#ifdef __cplusplus
extern "C" {
#endif
void g6n_history_advance(void);
void g6n_history_render(void);
void g6n_history_sr(void);
void g6n_history_gi(void);
void g6n_history_event(unsigned kind);
#ifdef __cplusplus
}
#endif
