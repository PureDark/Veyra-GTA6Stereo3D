// Native SR Wave64; preserve all native v0..63 except the two UV outputs.
// v64..108 are private temporaries; no extra SGPR/LDS/scratch allocation.
.org 0x4000
g6_sr_compose:
 s_cbranch_execz g6_sr_return
 s_waitcnt vmcnt(0) lgkmcnt(0)
 v_mov_b32 v64, s36
 v_mov_b32 v65, s37
 v_mov_b32 v66, s38
 v_mov_b32 v67, s39
 v_mov_b32 v68, s40
 v_mov_b32 v69, s41
 v_mov_b32 v70, s42
 v_mov_b32 v71, s43
 v_mov_b32 v72, vcc_lo
 v_mov_b32 v73, vcc_hi
 v_mov_b32 v74, exec_lo
 v_mov_b32 v104, s44
 v_mov_b32 v105, s45
 v_mov_b32 v106, exec_hi
 // Always reproduce the native current MV -> UV calculation exactly.
.if SR_PASS == 16
 v_mad_f32 v77, v0, s56, v55
 v_mad_f32 v78, v1, s57, v21
.elseif SR_PASS == 11
 v_mad_f32 v77, v0, vcc_lo, v20
 v_mad_f32 v78, v1, vcc_hi, v21
.else
 v_mad_f32 v77, v0, vcc_lo, v27
 v_mad_f32 v78, v1, vcc_hi, v26
.endif
 s_cselect_b32 s36, 1, 0
 v_mov_b32 v75, s36
 // Direct mode performs no depth or snapshot reads and no lens correction.
.if SR_PASS == 16
 s_load_dwordx2 s[36:37], s[2:3], 0x220
.elseif SR_PASS == 11
 s_load_dwordx2 s[36:37], s[2:3], 0x200
.else
 s_load_dwordx2 s[36:37], s[2:3], 0x240
.endif
 s_waitcnt lgkmcnt(0)
 s_load_dword s42, s[36:37], 0x1fc
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s42, 1
 s_cbranch_scc1 g6_sr_direct
 // Legacy two-step mode needs native depth at the exact source texel.
.if SR_PASS == 16
 s_load_dwordx8 s[36:43], s[0:1], 0x8b0
.else
 v_readfirstlane_b32 s36, v107
 v_readfirstlane_b32 s37, v108
 s_load_dwordx8 s[36:43], s[36:37], 0x8b0
.endif
 s_waitcnt lgkmcnt(0)
.if SR_PASS == 16
 image_load v80, v[9:10], s[36:43] dmask:0x1 dim:SQ_RSRC_IMG_2D
.elseif SR_PASS == 11
 image_load v80, v[12:13], s[36:43] dmask:0x1 dim:SQ_RSRC_IMG_2D
.else
 image_load v80, v[16:17], s[36:43] dmask:0x1 dim:SQ_RSRC_IMG_2D
.endif
 s_waitcnt vmcnt(0)
.if SR_PASS == 16
 s_load_dwordx2 s[36:37], s[2:3], 0x220
.elseif SR_PASS == 11
 s_load_dwordx2 s[36:37], s[2:3], 0x200
.else
 s_load_dwordx2 s[36:37], s[2:3], 0x240
.endif
 s_waitcnt lgkmcnt(0)
 s_load_dwordx2 s[38:39], s[36:37], 0x1e0
 s_load_dwordx2 s[40:41], s[36:37], 0x1e8
 s_load_dword s42, s[36:37], 0x1f0
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s42, 1
 s_cbranch_scc0 g6_sr_uniform_invalid
 s_cmp_lg_u64 s[38:39], 0
 s_cbranch_scc0 g6_sr_uniform_invalid
 v_mov_b32 v76, 0x220
 global_load_dwordx4 v[96:99], v76, s[36:37]
 s_waitcnt vmcnt(0)
 v_readfirstlane_b32 s42, v96
 s_cmp_eq_u32 s42, 1920
 s_cbranch_scc0 g6_sr_uniform_invalid
 v_readfirstlane_b32 s42, v97
 s_cmp_eq_u32 s42, 1080
 s_cbranch_scc0 g6_sr_uniform_invalid
 v_readfirstlane_b32 s42, v98
 s_cmp_eq_u32 s42, 1920
 s_cbranch_scc0 g6_sr_uniform_invalid
 v_mov_b32 v76, 0x230
 global_load_dwordx4 v[96:99], v76, s[36:37]
 v_mov_b32 v76, 0x200
 global_load_dwordx4 v[88:91], v76, s[36:37]
 v_mov_b32 v76, 0x210
 global_load_dwordx4 v[92:95], v76, s[36:37]
 s_load_dwordx2 s[42:43], s[36:37], 0x1f4
 s_waitcnt vmcnt(0) lgkmcnt(0)
 v_add_f32 v77, v77, v96
 v_add_f32 v78, v78, v97
 v_mov_b32 v102, v98
 v_mov_b32 v103, v99
.if SR_PASS == 16
 v_mad_f32 v81, 2.0, v55, -1.0
 v_mad_f32 v82, -2.0, v21, 1.0
.elseif SR_PASS == 11
 v_mad_f32 v81, 2.0, v20, -1.0
 v_mad_f32 v82, -2.0, v21, 1.0
.else
 v_mad_f32 v81, 2.0, v27, -1.0
 v_mad_f32 v82, -2.0, v26, 1.0
.endif
 v_mad_f32 v79, v88, v81, v91
 v_mad_f32 v79, v89, v82, v79
 v_mad_f32 v79, v90, v80, v79
 v_mad_f32 v87, v92, v81, v95
 v_mad_f32 v87, v93, v82, v87
 v_mad_f32 v87, v94, v80, v87
 v_rcp_f32 v83, v87
 v_mul_f32 v79, v79, v83
 v_mad_f32 v83, s43, |v79|, s42
 v_mov_b32 v96, s43
 // Uniform tolerance sanity, and lane-local projection/out-of-frame checks.
 s_mov_b64 s[44:45], exec
 v_cmpx_ge_f32_e64 s42, 0
 v_cmpx_ge_f32_e64 v96, 0
 v_cmpx_ge_f32_e64 v83, 0
 v_cmpx_lt_f32_e64 v83, 1.0
 v_cmpx_gt_f32_e64 v87, 0
 v_cmpx_gt_f32_e64 v79, 0
 v_cmpx_le_f32_e64 v79, 1.0
 v_cmpx_ge_f32_e64 v77, 0
 v_cmpx_lt_f32_e64 v77, 1.0
 v_cmpx_ge_f32_e64 v78, 0
 v_cmpx_lt_f32_e64 v78, 1.0
 s_cbranch_execz g6_sr_lanes_done
 // Match bilinear texture coordinates, clamping each corner independently.
 v_mad_f32 v81, 1920.0, v77, -0.5
 v_mad_f32 v82, 1080.0, v78, -0.5
 v_fract_f32 v84, v81
 v_fract_f32 v85, v82
 v_floor_f32 v81, v81
 v_floor_f32 v82, v82
 v_cvt_i32_f32 v81, v81
 v_cvt_i32_f32 v82, v82
 v_add_nc_u32 v86, 1, v81
 v_add_nc_u32 v87, 1, v82
 v_max_i32 v81, 0, v81
 v_max_i32 v82, 0, v82
 v_max_i32 v86, 0, v86
 v_max_i32 v87, 0, v87
 v_min_u32 v81, 1919, v81
 v_min_u32 v82, 1079, v82
 v_min_u32 v86, 1919, v86
 v_min_u32 v87, 1079, v87
 v_mul_lo_u32 v76, v82, 1920
 v_add_nc_u32 v76, v81, v76
 v_lshlrev_b32 v76, 3, v76
 global_load_dwordx2 v[88:89], v76, s[38:39] glc dlc
 v_mul_lo_u32 v76, v82, 1920
 v_add_nc_u32 v76, v86, v76
 v_lshlrev_b32 v76, 3, v76
 global_load_dwordx2 v[90:91], v76, s[38:39] glc dlc
 v_mul_lo_u32 v76, v87, 1920
 v_add_nc_u32 v76, v81, v76
 v_lshlrev_b32 v76, 3, v76
 global_load_dwordx2 v[92:93], v76, s[38:39] glc dlc
 v_mul_lo_u32 v76, v87, 1920
 v_add_nc_u32 v76, v86, v76
 v_lshlrev_b32 v76, 3, v76
 global_load_dwordx2 v[94:95], v76, s[38:39] glc dlc
 s_waitcnt vmcnt(0)
 v_mov_b32 v99, 0
 v_mov_b32 v100, 0
 v_mov_b32 v101, 0
.macro g6_sr_accumulate depth,motion,x,y
.if \x == 0
 v_sub_f32 v98, 1.0, v84
.else
 v_mov_b32 v98, v84
.endif
.if \y == 0
 v_sub_f32 v96, 1.0, v85
.else
 v_mov_b32 v96, v85
.endif
 v_mul_f32 v98, v98, v96
 v_lshlrev_b32 v96, 7, \depth
 v_cmp_gt_f32_e64 vcc, v96, 0
 v_cndmask_b32_e32 v98, 0, v98, vcc_lo
 v_sub_f32 v96, v96, v79
 v_cmp_le_f32_e64 vcc, |v96|, v83
 v_cndmask_b32_e32 v98, 0, v98, vcc_lo
 v_cvt_f32_f16 v96, \motion
 v_lshrrev_b32 v97, 16, \motion
 v_cvt_f32_f16 v97, v97
 v_cmp_class_f32_e64 vcc, v96, 0x1f8
 v_cndmask_b32_e32 v98, 0, v98, vcc_lo
 v_cmp_class_f32_e64 vcc, v97, 0x1f8
 v_cndmask_b32_e32 v98, 0, v98, vcc_lo
 // Multiplication by zero does not neutralize NaN: sanitize rejected values.
 v_cmp_gt_f32_e64 vcc, v98, 0
 v_cndmask_b32_e32 v96, 0, v96, vcc_lo
 v_cndmask_b32_e32 v97, 0, v97, vcc_lo
 v_mad_f32 v100, v96, v98, v100
 v_mad_f32 v101, v97, v98, v101
 v_add_f32 v99, v99, v98
.endm
 g6_sr_accumulate v88,v89,0,0
 g6_sr_accumulate v90,v91,1,0
 g6_sr_accumulate v92,v93,0,1
 g6_sr_accumulate v94,v95,1,1
 v_cmpx_gt_f32_e64 v99, 0x3727c5ac
 s_cbranch_execz g6_sr_lanes_done
 v_rcp_f32 v99, v99
 v_mul_f32 v100, v100, v99
 v_mul_f32 v101, v101, v99
 v_mad_f32 v86, v100, s40, v77
 v_mad_f32 v87, v101, s41, v78
 v_add_f32 v86, v86, v102
 v_add_f32 v87, v87, v103
 v_cmpx_ge_f32_e64 v86, 0
 v_cmpx_lt_f32_e64 v86, 1.0
 v_cmpx_ge_f32_e64 v87, 0
 v_cmpx_lt_f32_e64 v87, 1.0
g6_sr_lanes_done:
 s_mov_b64 s[42:43], exec
 s_mov_b64 exec, s[44:45]
.if SR_PASS == 16
 v_cndmask_b32_e64 v0, 2.0, v86, s[42:43]
 v_cndmask_b32_e64 v1, 2.0, v87, s[42:43]
.elseif SR_PASS == 11
 v_cndmask_b32_e64 v20, 2.0, v86, s[42:43]
 v_cndmask_b32_e64 v21, 2.0, v87, s[42:43]
.else
 v_cndmask_b32_e64 v51, 2.0, v86, s[42:43]
 v_cndmask_b32_e64 v50, 2.0, v87, s[42:43]
.endif
 s_branch g6_sr_restore
g6_sr_uniform_invalid:
.if SR_PASS == 16
 v_mov_b32 v0, 2.0
 v_mov_b32 v1, 2.0
.elseif SR_PASS == 11
 v_mov_b32 v20, 2.0
 v_mov_b32 v21, 2.0
.else
 v_mov_b32 v51, 2.0
 v_mov_b32 v50, 2.0
.endif
 s_branch g6_sr_restore
g6_sr_direct:
.if SR_PASS == 16
 v_mov_b32 v0, v77
 v_mov_b32 v1, v78
.elseif SR_PASS == 11
 v_mov_b32 v20, v77
 v_mov_b32 v21, v78
.else
 v_mov_b32 v51, v77
 v_mov_b32 v50, v78
.endif
g6_sr_restore:
 v_readfirstlane_b32 s44, v104
 v_readfirstlane_b32 s45, v105
 v_readfirstlane_b32 s37, v65
 v_readfirstlane_b32 s38, v66
 v_readfirstlane_b32 s39, v67
 v_readfirstlane_b32 s40, v68
 v_readfirstlane_b32 s41, v69
 v_readfirstlane_b32 s42, v70
 v_readfirstlane_b32 s43, v71
 v_readfirstlane_b32 vcc_lo, v72
 v_readfirstlane_b32 vcc_hi, v73
 v_readfirstlane_b32 s36, v75
 s_cmp_lg_u32 s36, 0
 v_readfirstlane_b32 s36, v64
 s_branch g6_sr_return
.if SR_PASS != 16
// Original s0:1 is overwritten with EXEC immediately before the motion UV.
// This preceding trampoline preserves only that immutable table pointer.
g6_sr_capture_table:
 v_mov_b32 v107, s0
 v_mov_b32 v108, s1
 s_mov_b64 s[0:1], exec
 s_waitcnt vmcnt(0)
 s_branch g6_sr_table_return
.endif
g6_sr_end:
