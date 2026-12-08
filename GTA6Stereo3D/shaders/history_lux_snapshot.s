// Wave64, one 8x8 group. Only lane0 copies current LuxCompressionInfo.
// Root: source64, destination64, generation64; remaining immutable upload zero.
// Uses s0:s11 and v0:v7, within motion_dispatch's established resource budget.
// The generation store follows coefficient completion; the enclosing DCB
// barrier, not the generation tag alone, supplies consumer visibility.
.text
.global g6ls_copy
g6ls_copy:
 s_mov_b64 exec, 1
 s_load_dwordx8 s[4:11], s[0:1], 0
 s_waitcnt lgkmcnt(0)
 v_mov_b32 v0, 0
 global_load_dwordx4 v[4:7], v0, s[4:5] glc dlc
 s_waitcnt vmcnt(0)
 global_store_dwordx4 v0, v[4:7], s[6:7] glc
 s_waitcnt_vscnt null, 0
 v_mov_b32 v4, s8
 v_mov_b32 v5, s9
 v_mov_b32 v0, 16
 global_store_dwordx2 v0, v[4:5], s[6:7] glc
 s_waitcnt_vscnt null, 0
 s_endpgm
