// Included by build_gi_motion.py after the byte-exact original native shader.
// GI_PASS is 53 or 54. Native v0..55 stay intact except the two UV outputs.
// Saved scalar/VCC/EXEC/SCC: v56..67. Scratch: v68..94. v95 carries UV.y
// to the second tiny patch. No additional SGPR, LDS, scratch or resource slot.
.org 0x2000
g6_gi_compose:
 s_cbranch_execz g6_gi_return
 s_waitcnt vmcnt(0) lgkmcnt(0)
 v_mov_b32 v56, s36
 v_mov_b32 v57, s37
 v_mov_b32 v58, s38
 v_mov_b32 v59, s39
 v_mov_b32 v60, s40
 v_mov_b32 v61, s41
 v_mov_b32 v62, s42
 v_mov_b32 v63, s43
 v_mov_b32 v64, vcc_lo
 v_mov_b32 v65, vcc_hi
 v_mov_b32 v66, exec_lo
 // Native current MV -> UV calculation.
.if GI_PASS == 53
 v_mad_f32 v69, v3, s72, v26
 v_mad_f32 v70, v4, s73, v27
.else
 v_mad_f32 v69, v9, s36, v25
 v_mad_f32 v70, v10, s37, v26
.endif
 s_cselect_b32 s36, 1, 0
 v_mov_b32 v67, s36
 // The existing CB0 pointer points at a native immutable 608B upload.
 s_load_dwordx2 s[36:37], s[2:3], 0x350
 s_waitcnt lgkmcnt(0)
 s_load_dword s42, s[36:37], 0x1fc
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s42, 1
 s_cbranch_scc1 g6_gi_direct
 // Only legacy composition reconstructs native device depth.
 v_rcp_f32 v72, v35
.if GI_PASS == 53
 v_mul_f32 v72, s90, v72
 v_add_f32 v73, 1.0, s91
.else
 v_mul_f32 v72, s38, v72
 v_add_f32 v73, 1.0, s39
.endif
 v_sub_f32 v72, v73, v72
 s_load_dwordx2 s[38:39], s[36:37], 0x1e0
 s_load_dwordx2 s[40:41], s[36:37], 0x1e8
 s_load_dword s42, s[36:37], 0x1f0
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s42, 1
 s_cbranch_scc0 g6_gi_uniform_invalid
 s_cmp_lg_u64 s[38:39], 0
 s_cbranch_scc0 g6_gi_uniform_invalid
 v_mov_b32 v68, 0x220
 global_load_dwordx4 v[88:91], v68, s[36:37]
 s_waitcnt vmcnt(0)
 v_readfirstlane_b32 s42, v88
 s_cmp_eq_u32 s42, 1920
 s_cbranch_scc0 g6_gi_uniform_invalid
 v_readfirstlane_b32 s42, v89
 s_cmp_eq_u32 s42, 1080
 s_cbranch_scc0 g6_gi_uniform_invalid
 v_readfirstlane_b32 s42, v90
 s_cmp_eq_u32 s42, 1920
 s_cbranch_scc0 g6_gi_uniform_invalid
 v_mov_b32 v68, 0x230
 global_load_dwordx4 v[88:91], v68, s[36:37]
 v_mov_b32 v68, 0x200
 global_load_dwordx4 v[80:83], v68, s[36:37]
 v_mov_b32 v68, 0x210
 global_load_dwordx4 v[84:87], v68, s[36:37]
 s_load_dwordx2 s[42:43], s[36:37], 0x1f4
 s_waitcnt vmcnt(0) lgkmcnt(0)
 v_add_f32 v69, v69, v88
 v_add_f32 v70, v70, v89
 v_mov_b32 v94, v90
 v_mov_b32 v95, v91
.if GI_PASS == 53
 v_mad_f32 v73, 2.0, v26, -1.0
 v_mad_f32 v74, -2.0, v27, 1.0
.else
 v_mad_f32 v73, 2.0, v25, -1.0
 v_mad_f32 v74, -2.0, v26, 1.0
.endif
 v_mad_f32 v71, v80, v73, v83
 v_mad_f32 v71, v81, v74, v71
 v_mad_f32 v71, v82, v72, v71
 v_mad_f32 v79, v84, v73, v87
 v_mad_f32 v79, v85, v74, v79
 v_mad_f32 v79, v86, v72, v79
 v_rcp_f32 v75, v79
 v_mul_f32 v71, v71, v75
 v_mad_f32 v75, s43, |v71|, s42
 v_mov_b32 v88, s43
 // Uniform tolerance sanity, and lane-local projection/out-of-frame checks.
 s_mov_b32 s43, exec_lo
 v_cmpx_ge_f32_e64 s42, 0
 v_cmpx_ge_f32_e64 v88, 0
 v_cmpx_ge_f32_e64 v75, 0
 v_cmpx_lt_f32_e64 v75, 1.0
 v_cmpx_gt_f32_e64 v79, 0
 v_cmpx_gt_f32_e64 v71, 0
 v_cmpx_le_f32_e64 v71, 1.0
 v_cmpx_ge_f32_e64 v69, 0
 v_cmpx_lt_f32_e64 v69, 1.0
 v_cmpx_ge_f32_e64 v70, 0
 v_cmpx_lt_f32_e64 v70, 1.0
 s_cbranch_execz g6_gi_lanes_done
 // Match bilinear texture coordinates, clamping each corner independently.
 v_mad_f32 v73, 1920.0, v69, -0.5
 v_mad_f32 v74, 1080.0, v70, -0.5
 v_fract_f32 v76, v73
 v_fract_f32 v77, v74
 v_floor_f32 v73, v73
 v_floor_f32 v74, v74
 v_cvt_i32_f32 v73, v73
 v_cvt_i32_f32 v74, v74
 v_add_nc_u32 v78, 1, v73
 v_add_nc_u32 v79, 1, v74
 v_max_i32 v73, 0, v73
 v_max_i32 v74, 0, v74
 v_max_i32 v78, 0, v78
 v_max_i32 v79, 0, v79
 v_min_u32 v73, 1919, v73
 v_min_u32 v74, 1079, v74
 v_min_u32 v78, 1919, v78
 v_min_u32 v79, 1079, v79
 v_mul_lo_u32 v68, v74, 1920
 v_add_nc_u32 v68, v73, v68
 v_lshlrev_b32 v68, 3, v68
 global_load_dwordx2 v[80:81], v68, s[38:39] glc dlc
 v_mul_lo_u32 v68, v74, 1920
 v_add_nc_u32 v68, v78, v68
 v_lshlrev_b32 v68, 3, v68
 global_load_dwordx2 v[82:83], v68, s[38:39] glc dlc
 v_mul_lo_u32 v68, v79, 1920
 v_add_nc_u32 v68, v73, v68
 v_lshlrev_b32 v68, 3, v68
 global_load_dwordx2 v[84:85], v68, s[38:39] glc dlc
 v_mul_lo_u32 v68, v79, 1920
 v_add_nc_u32 v68, v78, v68
 v_lshlrev_b32 v68, 3, v68
 global_load_dwordx2 v[86:87], v68, s[38:39] glc dlc
 s_waitcnt vmcnt(0)
 v_mov_b32 v91, 0
 v_mov_b32 v92, 0
 v_mov_b32 v93, 0
.macro g6_gi_accumulate depth,motion,x,y
.if \x == 0
 v_sub_f32 v90, 1.0, v76
.else
 v_mov_b32 v90, v76
.endif
.if \y == 0
 v_sub_f32 v88, 1.0, v77
.else
 v_mov_b32 v88, v77
.endif
 v_mul_f32 v90, v90, v88
 v_lshlrev_b32 v88, 7, \depth
 v_cmp_gt_f32_e64 vcc_lo, v88, 0
 v_cndmask_b32_e32 v90, 0, v90, vcc_lo
 v_sub_f32 v88, v88, v71
 v_cmp_le_f32_e64 vcc_lo, |v88|, v75
 v_cndmask_b32_e32 v90, 0, v90, vcc_lo
 v_cvt_f32_f16 v88, \motion
 v_lshrrev_b32 v89, 16, \motion
 v_cvt_f32_f16 v89, v89
 v_cmp_class_f32_e64 vcc_lo, v88, 0x1f8
 v_cndmask_b32_e32 v90, 0, v90, vcc_lo
 v_cmp_class_f32_e64 vcc_lo, v89, 0x1f8
 v_cndmask_b32_e32 v90, 0, v90, vcc_lo
 // Multiplication by zero does not neutralize NaN: sanitize rejected values.
 v_cmp_gt_f32_e64 vcc_lo, v90, 0
 v_cndmask_b32_e32 v88, 0, v88, vcc_lo
 v_cndmask_b32_e32 v89, 0, v89, vcc_lo
 v_mad_f32 v92, v88, v90, v92
 v_mad_f32 v93, v89, v90, v93
 v_add_f32 v91, v91, v90
.endm
 g6_gi_accumulate v80,v81,0,0
 g6_gi_accumulate v82,v83,1,0
 g6_gi_accumulate v84,v85,0,1
 g6_gi_accumulate v86,v87,1,1
 v_cmpx_gt_f32_e64 v91, 0x3727c5ac
 s_cbranch_execz g6_gi_lanes_done
 v_rcp_f32 v91, v91
 v_mul_f32 v92, v92, v91
 v_mul_f32 v93, v93, v91
 v_mad_f32 v78, v92, s40, v69
 v_mad_f32 v79, v93, s41, v70
 v_add_f32 v78, v78, v94
 v_add_f32 v79, v79, v95
 v_cmpx_ge_f32_e64 v78, 0
 v_cmpx_lt_f32_e64 v78, 1.0
 v_cmpx_ge_f32_e64 v79, 0
 v_cmpx_lt_f32_e64 v79, 1.0
g6_gi_lanes_done:
 s_mov_b32 s42, exec_lo
 s_mov_b32 exec_lo, s43
.if GI_PASS == 53
 v_cndmask_b32_e64 v3, 2.0, v78, s42
.else
 v_cndmask_b32_e64 v28, 2.0, v78, s42
.endif
 v_cndmask_b32_e64 v95, 2.0, v79, s42
 s_branch g6_gi_restore
g6_gi_uniform_invalid:
.if GI_PASS == 53
 v_mov_b32 v3, 2.0
.else
 v_mov_b32 v28, 2.0
.endif
 v_mov_b32 v95, 2.0
 s_branch g6_gi_restore
g6_gi_direct:
.if GI_PASS == 53
 v_mov_b32 v3, v69
.else
 v_mov_b32 v28, v69
.endif
 v_mov_b32 v95, v70
g6_gi_restore:
 v_readfirstlane_b32 s37, v57
 v_readfirstlane_b32 s38, v58
 v_readfirstlane_b32 s39, v59
 v_readfirstlane_b32 s40, v60
 v_readfirstlane_b32 s41, v61
 v_readfirstlane_b32 s42, v62
 v_readfirstlane_b32 s43, v63
 v_readfirstlane_b32 vcc_lo, v64
 v_readfirstlane_b32 vcc_hi, v65
 v_readfirstlane_b32 s36, v67
 s_cmp_lg_u32 s36, 0
 v_readfirstlane_b32 s36, v56
 s_branch g6_gi_return
g6_gi_end:
