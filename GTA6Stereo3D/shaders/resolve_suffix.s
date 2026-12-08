.text
.org 0x1aec
g6_resolve_patch:
 s_branch g6_resolve_override
 s_nop 0
.org 0x1af4
g6_resolve_stock:
.org 0x1b04
g6_resolve_history:
.org 0x2000
g6_resolve_override:
 // Immutable slot/profile variants are selected when CPU records the dispatch.
 // Preserve v0..99. The scoped program descriptor allocates 112 Wave32 VGPRs.
 s_load_dwordx8 s[4:11], s[2:3], 0xd0
 s_waitcnt lgkmcnt(0)
 image_load v[100:102], v[28:29], s[4:11] dmask:0x7 dim:SQ_RSRC_IMG_2D
 s_waitcnt vmcnt(0)
 v_mov_b32 v103, 1.0
 s_load_dwordx8 s[4:11], s[2:3], 0x270
 s_waitcnt lgkmcnt(0)
 image_store v[100:103], v[28:29], s[4:11] dmask:0xf dim:SQ_RSRC_IMG_2D
 // View the HDR input without clipping it before transport. This mapping is
 // spatially local and has no history/jitter sampling; it only changes capture.
 s_mov_b32 s4, 0x55667788
 s_mov_b32 s5, 0x11223344
 s_load_dwordx2 s[4:5], s[4:5], 128
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s4, 0
 s_cbranch_scc1 g6_capture_display_ready
g6_capture_display:
 v_max_f32 v100, 0, v100
 v_max_f32 v101, 0, v101
 v_max_f32 v102, 0, v102
 v_mul_f32 v100, s5, v100
 v_mul_f32 v101, s5, v101
 v_mul_f32 v102, s5, v102
 v_max_f32 v104, v100, v101
 v_max_f32 v104, v104, v102
 v_add_f32 v104, 1.0, v104
 v_rcp_f32 v104, v104
 v_mul_f32 v100, v104, v100
 v_mul_f32 v101, v104, v101
 v_mul_f32 v102, v104, v102
g6_capture_display_ready:
 // Native texel -> reserved Data TL, before any game enlargement/post effects.
 // HDR: linear Rec.709 (1 = 100 nits) -> Rec.2020 -> PQ. SDR: sRGB.
 s_mov_b32 s4, 0x33445566
 s_cmp_eq_u32 s4, 2
 s_cbranch_scc1 g6_capture_sdr
 v_mul_f32 v104, 0.627403896, v100
 v_fma_f32 v104, 0.329283038, v101, v104
 v_fma_f32 v104, 0.043313066, v102, v104
 v_mul_f32 v105, 0.069097289, v100
 v_fma_f32 v105, 0.919540395, v101, v105
 v_fma_f32 v105, 0.011362316, v102, v105
 v_mul_f32 v106, 0.016391439, v100
 v_fma_f32 v106, 0.088013308, v101, v106
 v_fma_f32 v106, 0.895595253, v102, v106
 v_mul_f32 v104, 0.01, v104
 v_max_f32 v104, 0, v104
 v_min_f32 v104, 1.0, v104
 v_log_f32 v104, v104
 v_mul_f32 v104, 0.1593017578125, v104
 v_exp_f32 v104, v104
 v_fma_f32 v107, 18.6875, v104, 1.0
 v_mul_f32 v104, 18.8515625, v104
 v_add_f32 v104, 0.8359375, v104
 v_rcp_f32 v107, v107
 v_mul_f32 v104, v107, v104
 v_log_f32 v104, v104
 v_mul_f32 v104, 78.84375, v104
 v_exp_f32 v104, v104
 v_mul_f32 v105, 0.01, v105
 v_max_f32 v105, 0, v105
 v_min_f32 v105, 1.0, v105
 v_log_f32 v105, v105
 v_mul_f32 v105, 0.1593017578125, v105
 v_exp_f32 v105, v105
 v_fma_f32 v107, 18.6875, v105, 1.0
 v_mul_f32 v105, 18.8515625, v105
 v_add_f32 v105, 0.8359375, v105
 v_rcp_f32 v107, v107
 v_mul_f32 v105, v107, v105
 v_log_f32 v105, v105
 v_mul_f32 v105, 78.84375, v105
 v_exp_f32 v105, v105
 v_mul_f32 v106, 0.01, v106
 v_max_f32 v106, 0, v106
 v_min_f32 v106, 1.0, v106
 v_log_f32 v106, v106
 v_mul_f32 v106, 0.1593017578125, v106
 v_exp_f32 v106, v106
 v_fma_f32 v107, 18.6875, v106, 1.0
 v_mul_f32 v106, 18.8515625, v106
 v_add_f32 v106, 0.8359375, v106
 v_rcp_f32 v107, v107
 v_mul_f32 v106, v107, v106
 v_log_f32 v106, v106
 v_mul_f32 v106, 78.84375, v106
 v_exp_f32 v106, v106
 s_branch g6_capture_store
g6_capture_sdr:
 v_mov_b32 v104, v100
 v_mov_b32 v105, v101
 v_mov_b32 v106, v102
 v_max_f32 v104, 0, v104
 v_min_f32 v104, 1.0, v104
 v_mul_f32 v107, 12.92, v104
 v_cmp_ge_f32_e32 vcc_lo, 0.0031308, v104
 v_log_f32 v104, v104
 v_mul_f32 v104, 0.4166666667, v104
 v_exp_f32 v104, v104
 v_mul_f32 v104, 1.055, v104
 v_add_f32 v104, -0.055, v104
 v_cndmask_b32_e32 v104, v104, v107, vcc_lo
 v_max_f32 v105, 0, v105
 v_min_f32 v105, 1.0, v105
 v_mul_f32 v107, 12.92, v105
 v_cmp_ge_f32_e32 vcc_lo, 0.0031308, v105
 v_log_f32 v105, v105
 v_mul_f32 v105, 0.4166666667, v105
 v_exp_f32 v105, v105
 v_mul_f32 v105, 1.055, v105
 v_add_f32 v105, -0.055, v105
 v_cndmask_b32_e32 v105, v105, v107, vcc_lo
 v_max_f32 v106, 0, v106
 v_min_f32 v106, 1.0, v106
 v_mul_f32 v107, 12.92, v106
 v_cmp_ge_f32_e32 vcc_lo, 0.0031308, v106
 v_log_f32 v106, v106
 v_mul_f32 v106, 0.4166666667, v106
 v_exp_f32 v106, v106
 v_mul_f32 v106, 1.055, v106
 v_add_f32 v106, -0.055, v106
 v_cndmask_b32_e32 v106, v106, v107, vcc_lo
g6_capture_store:
 s_mov_b32 s4, 0x55667788
 s_mov_b32 s5, 0x11223344
 s_load_dwordx8 s[4:11], s[4:5], 0
 s_waitcnt lgkmcnt(0)
 v_mov_b32 v107, 1.0
 image_store v[104:107], v[28:29], s[4:11] dmask:0xf dim:SQ_RSRC_IMG_2D
 // Freeze the wire records while TAA still owns depth/MV. Later UI may reuse
 // those resources; checksum and payload must read the same immutable bytes.
 s_mov_b32 s4, 0x55667788
 s_mov_b32 s5, 0x11223344
 s_load_dwordx8 s[4:11], s[4:5], 48
 s_waitcnt lgkmcnt(0)
 image_load v104, v[28:29], s[4:11] dmask:0x1 dim:SQ_RSRC_IMG_2D
 s_waitcnt vmcnt(0)
 // Match the existing E8M16 nearest/even and invalid-value representation.
 v_lshrrev_b32 v105, 7, v104
 v_and_b32 v105, 1, v105
 v_add_nc_u32 v106, 63, v104
 v_add_nc_u32 v106, v105, v106
 v_lshrrev_b32 v100, 7, v106
 v_cmp_gt_u32_e32 vcc_lo, 0xff0000, v100
 v_cndmask_b32_e32 v100, 0xffffff, v100, vcc_lo
 v_cmp_ge_u32_e32 vcc_lo, 0x7f7fffff, v104
 v_cndmask_b32_e32 v100, 0xffffff, v100, vcc_lo
 v_and_b32 v105, 0x7fffffff, v104
 v_cmp_eq_u32_e32 vcc_lo, 0, v105
 v_cndmask_b32_e64 v100, v100, 0, vcc_lo
g6_raw_motion_begin:
 // Optional adjacent export from the raw late snapshot. Its lifetime and
 // visibility are covered by the same graphics FIFO and completion gate.
 s_mov_b32 s4, 0x55667788
 s_mov_b32 s5, 0x11223344
 s_load_dwordx4 s[4:7], s[4:5], 176
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u64 s[4:5], 0
 s_cbranch_scc1 g6_legacy_motion_load
 v_mul_lo_u32 v102, v29, 1920
 v_add_nc_u32 v102, v28, v102
 v_lshlrev_b32 v102, 3, v102
 v_add_nc_u32 v102, 4, v102
 s_mov_b32 s10, exec_lo
 v_cmpx_gt_u32_e32 1920, v28
 v_cmpx_gt_u32_e32 1080, v29
 global_load_dword v101, v102, s[4:5] glc dlc
 s_waitcnt vmcnt(0)
 v_cvt_f32_f16 v104, v101
 v_lshrrev_b32 v105, 16, v101
 v_cvt_f32_f16 v105, v105
 v_add_f32 v104, s6, v104
 v_add_f32 v105, s7, v105
 v_cvt_pkrtz_f16_f32 v101, v104, v105
 s_mov_b32 exec_lo, s10
 s_branch g6_raw_motion_done
g6_legacy_motion_load:
 s_mov_b32 s4, 0x55667788
 s_mov_b32 s5, 0x11223344
 s_load_dwordx8 s[4:11], s[4:5], 80
 s_waitcnt lgkmcnt(0)
 image_load v[104:105], v[28:29], s[4:11] dmask:0x3 dim:SQ_RSRC_IMG_2D
 s_waitcnt vmcnt(0)
 v_cvt_pkrtz_f16_f32 v101, v104, v105
g6_raw_motion_done:
 // A CPU recorder can run before the preceding MV jobs are recorded. Check
 // their GPU publication, after graphics FIFO/barriers, before exporting.
 s_mov_b32 s4, 0x55667788
 s_mov_b32 s5, 0x11223344
 s_load_dwordx4 s[4:7], s[4:5], 112
 s_waitcnt lgkmcnt(0)
 s_cmp_lg_u64 s[4:5], 0
 s_cbranch_scc0 g6_motion_export_ready
 v_mov_b32 v102, 0
 global_load_dwordx2 v[104:105], v102, s[4:5] glc dlc
 s_waitcnt vmcnt(0)
 v_cmp_eq_u64_e64 vcc_lo, v[104:105], s[6:7]
 v_cndmask_b32_e32 v101, 0, v101, vcc_lo
g6_motion_export_ready:
 s_mov_b32 s4, 0x55667788
 s_mov_b32 s5, 0x11223344
 s_load_dwordx2 s[4:5], s[4:5], 40
 s_waitcnt lgkmcnt(0)
 v_mul_lo_u32 v102, v29, 1920
 v_add_nc_u32 v102, v28, v102
 v_lshlrev_b32 v102, 3, v102
 s_mov_b32 s6, exec_lo
 v_cmpx_gt_u32_e32 1920, v28
 v_cmpx_gt_u32_e32 1080, v29
 global_store_dwordx2 v102, v[100:101], s[4:5] glc
 s_mov_b32 exec_lo, s6
 s_waitcnt_vscnt null, 0
 // Freeze the class predicate at the same coordinates and in the same slot.
 s_mov_b32 s4, 0x55667788
 s_mov_b32 s5, 0x11223344
 s_load_dwordx2 s[8:9], s[4:5], 136
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u64 s[8:9], 0
 s_cbranch_scc1 g6_ped_done
 s_load_dwordx8 s[4:11], s[4:5], 144
 s_waitcnt lgkmcnt(0)
 image_load v104, v[28:29], s[4:11] dmask:0x1 dim:SQ_RSRC_IMG_2D
 s_mov_b32 s6, exec_lo
 v_cmpx_gt_u32_e32 1920, v28
 v_cmpx_gt_u32_e32 1080, v29
 s_waitcnt vmcnt(0)
 // One byte in the existing snapshot: bit 0 is PED/hair, bit 1 is vehicle.
 v_and_b32 v106, 7, v104
 v_and_b32 v104, 3, v106
 v_cmp_eq_u32_e32 vcc_lo, 1, v104
 v_mov_b32 v105, 1
 v_cndmask_b32_e32 v104, 0, v105, vcc_lo
 v_cmp_eq_u32_e32 vcc_lo, 2, v106
 v_mov_b32 v105, 2
 v_cndmask_b32_e32 v104, v104, v105, vcc_lo
 v_lshrrev_b32 v102, 3, v102
 s_mov_b32 s4, 0x55667788
 s_mov_b32 s5, 0x11223344
 s_load_dwordx2 s[4:5], s[4:5], 136
 s_waitcnt lgkmcnt(0)
 global_store_byte v102, v104, s[4:5] glc
 s_mov_b32 exec_lo, s6
 s_waitcnt_vscnt null, 0
g6_ped_done:
 // Diagnostic witness belongs to this reserved slot, after its stores.
 s_mov_b32 s6, exec_lo
 s_mov_b32 s4, 0x55667788
 s_mov_b32 s5, 0x11223344
 v_cmpx_eq_u32_e32 0, v28
 v_cmpx_eq_u32_e32 0, v29
 v_mov_b32 v100, 32
 v_mov_b32 v101, 0x47365238
 global_store_dword v100, v101, s[4:5] glc
 s_mov_b32 exec_lo, s6
 s_load_dwordx8 s[4:11], s[2:3], 0x270
 s_waitcnt lgkmcnt(0)
 s_cmp_lg_u32 0, s88
 s_branch g6_resolve_history
