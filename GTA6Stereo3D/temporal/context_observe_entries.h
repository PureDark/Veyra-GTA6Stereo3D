#pragma once
// Graph prefix includes one RIP-relative CMP, explicitly relocated in .s.
// Its PUSH RAX is only local padding; RAX is overwritten at 0x68fe439.
#define G6X_OBSERVE_ENTRIES(X) \
    X(1, "graph", g6n_context_graph, 0x68fe420ull, 0x68fe432ull, \
      "\x55\x48\x89\xe5\x41\x57\x41\x56\x53\x50\x48\x83\x3d\x5e\xba\xee\x03\x00") \
    X(2, "primary-prepare", g6n_context_prepare, 0x1d82240ull, 0x1d8224cull, \
      "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54")
