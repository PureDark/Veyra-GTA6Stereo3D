.macro g6_direct_gate_body result, native_cb, valid_offset, save, common_slot
// Included inside each immutable GI/SR suffix. GATE_* identify the exact
// original native history-valid load. Preserve all registers other than its
// result and private high VGPRs; no resource, program or in-flight CB writes.
g6_direct_gate:
 s_load_dword \result, \native_cb, \valid_offset
 s_cbranch_execz g6_direct_gate_return
 s_waitcnt vmcnt(0) lgkmcnt(0)
 .set g6_save_index, 0
 .rept 8
 v_mov_b32 v[\save+g6_save_index], s[36+g6_save_index]
 .set g6_save_index, g6_save_index+1
 .endr
 s_cselect_b32 s36, 1, 0
 v_mov_b32 v[\save+8], s36
 s_load_dwordx2 s[36:37], s[2:3], \common_slot
 s_waitcnt lgkmcnt(0)
 s_load_dword s38, s[36:37], 0x1fc
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s38, 0
 s_cbranch_scc1 g6_direct_gate_restore
 s_cmp_eq_u32 s38, 1
 s_cbranch_scc0 g6_direct_gate_cold
 s_cmp_lg_u32 \result, 0
 s_cbranch_scc0 g6_direct_gate_restore
 s_load_dword s38, s[36:37], 0x1f0
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s38, 1
 s_cbranch_scc0 g6_direct_gate_cold
 s_load_dwordx2 s[38:39], s[36:37], 0x240
 s_load_dwordx2 s[40:41], s[36:37], 0x248
 s_waitcnt lgkmcnt(0)
 s_cmp_lg_u64 s[38:39], 0
 s_cbranch_scc0 g6_direct_gate_cold
 s_cmp_lg_u64 s[40:41], 0
 s_cbranch_scc0 g6_direct_gate_cold
 // The compose command publishes this tag only after both raw snapshots
 // match. Its existing full GPU completion barrier orders this coherent read.
 s_load_dwordx2 s[42:43], s[38:39], 0 glc
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u64 s[42:43], s[40:41]
 s_cbranch_scc1 g6_direct_gate_restore
g6_direct_gate_cold:
 s_mov_b32 \result, 0
g6_direct_gate_restore:
 .set g6_save_index, 1
 .rept 7
 v_readfirstlane_b32 s[36+g6_save_index], v[\save+g6_save_index]
 .set g6_save_index, g6_save_index+1
 .endr
 v_readfirstlane_b32 s36, v[\save+8]
 s_cmp_lg_u32 s36, 0
 v_readfirstlane_b32 s36, v[\save]
 s_branch g6_direct_gate_return

.endm
