// Wave64, 8x8; s0:s1 immutable root, s2:s3 group XY, v0:v1 local XY.
// CPU entry has no per-pixel work. All kernels preserve raw snapshot data.
.text
.macro pixel
 v_lshlrev_b32 v2, 3, s2
 v_lshlrev_b32 v3, 3, s3
 v_add_nc_u32 v2, v0, v2
 v_add_nc_u32 v3, v1, v3
 v_cmpx_gt_u32_e64 1920, v2
 v_cmpx_gt_u32_e64 1080, v3
 v_mul_lo_u32 v4, v3, 1920
 v_add_nc_u32 v4, v2, v4
 v_lshlrev_b32 v4, 3, v4
.endm
.global g6mf_capture
g6mf_capture:
 pixel
 s_cbranch_execz capture_end
 s_load_dwordx8 s[4:11], s[0:1], 0
 s_load_dwordx8 s[12:19], s[0:1], 32
 s_load_dwordx2 s[28:29], s[0:1], 96
 s_load_dwordx2 s[48:49], s[0:1], 208
 s_load_dwordx4 s[40:43], s[0:1], 224
 s_waitcnt lgkmcnt(0)
 s_cmp_lg_u64 s[48:49], 0
 s_cbranch_scc0 capture_end
 s_cmp_lg_u64 s[40:41], 0
 s_cbranch_scc0 capture_source
 v_mov_b32 v31, 0
 global_load_dwordx2 v[20:21], v31, s[40:41] glc dlc
 s_waitcnt vmcnt(0)
 v_cmpx_eq_u64_e64 v[20:21], s[42:43]
 s_cbranch_execz capture_end
capture_source:
 image_load v5, v[2:3], s[4:11] dmask:1 dim:SQ_RSRC_IMG_2D
 image_load v[7:8], v[2:3], s[12:19] dmask:3 dim:SQ_RSRC_IMG_2D
 s_waitcnt vmcnt(0)
 v_cvt_pkrtz_f16_f32 v6, v7, v8
 global_store_dwordx2 v4, v[5:6], s[28:29] glc
 s_waitcnt_vscnt null, 0
 // Only global pixel (0,0) publishes identity. The enclosing graphics
 // barrier, not this tag, makes the whole image visible to consumers.
 v_cmpx_eq_u32_e64 v2, 0
 v_cmpx_eq_u32_e64 v3, 0
 s_cbranch_execz capture_end
 v_mov_b32 v5, s48
 v_mov_b32 v6, s49
 v_mov_b32 v31, 0xff0000
 global_store_dwordx2 v31, v[5:6], s[28:29] glc
 s_waitcnt_vscnt null, 0
capture_end:
 s_endpgm

.org 0x1000
.global g6mf_compose
g6mf_compose:
 pixel
 s_cbranch_execz compose_end
 s_mov_b64 s[60:61], exec
 s_mov_b32 s53, 0
 v_mov_b32 v0, 0
 v_mov_b32 v29, 0
 v_mov_b32 v30, 0
 s_load_dwordx8 s[20:27], s[0:1], 64
 s_load_dwordx4 s[28:31], s[0:1], 96
 s_load_dword s52, s[0:1], 112
 s_load_dwordx2 s[32:33], s[0:1], 120
 s_load_dwordx2 s[34:35], s[0:1], 128
 s_load_dwordx2 s[36:37], s[0:1], 136
 s_load_dwordx2 s[38:39], s[0:1], 144
 s_load_dwordx8 s[44:51], s[0:1], 160
 s_load_dwordx2 s[40:41], s[0:1], 192
 s_load_dwordx2 s[42:43], s[0:1], 200
 s_load_dwordx2 s[54:55], s[0:1], 208
 s_load_dwordx2 s[56:57], s[0:1], 216
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s52, 1
 s_cbranch_scc0 compose_store
 s_cmp_lg_u64 s[30:31], 0
 s_cbranch_scc0 compose_store
 s_cmp_lg_u64 s[54:55], 0
 s_cbranch_scc0 compose_store
 s_cmp_lg_u64 s[56:57], 0
 s_cbranch_scc0 compose_store
 v_mov_b32 v31, 0xff0000
 global_load_dwordx2 v[5:6], v31, s[28:29] glc dlc
 s_waitcnt vmcnt(0)
 v_cmpx_eq_u64_e64 v[5:6], s[54:55]
 s_cbranch_execz compose_invalid
 global_load_dwordx2 v[5:6], v31, s[30:31] glc dlc
 s_waitcnt vmcnt(0)
 v_cmpx_eq_u64_e64 v[5:6], s[56:57]
 s_cbranch_execz compose_invalid
 s_mov_b32 s53, 1
 global_load_dwordx2 v[5:6], v4, s[28:29] glc dlc
 s_waitcnt vmcnt(0)
 v_cvt_f32_f16 v7, v6
 v_lshrrev_b32 v8, 16, v6
 v_cvt_f32_f16 v8, v8
 v_cvt_f32_u32 v9, v2
 v_cvt_f32_u32 v10, v3
 v_add_f32 v9, 0.5, v9
 v_add_f32 v10, 0.5, v10
 v_mul_f32 v9, 0x3a088889, v9
 v_mul_f32 v10, 0x3a72b9d6, v10
 v_mad_f32 v11, s32, v7, v9
 v_mad_f32 v12, s33, v8, v10
 v_add_f32 v11, s36, v11
 v_add_f32 v12, s37, v12
 v_mad_f32 v22, 2.0, v9, -1.0
 v_mad_f32 v23, -2.0, v10, 1.0
 v_mad_f32 v13, s44, v22, s47
 v_mad_f32 v13, s45, v23, v13
 v_mad_f32 v13, s46, v5, v13
 v_mad_f32 v14, s48, v22, s51
 v_mad_f32 v14, s49, v23, v14
 v_mad_f32 v14, s50, v5, v14
 v_rcp_f32 v23, v14
 v_mul_f32 v13, v13, v23
 v_mad_f32 v15, s41, |v13|, s40
 v_cmpx_gt_f32_e64 v14, 0
 v_cmpx_gt_f32_e64 v13, 0
 v_cmpx_le_f32_e64 v13, 1.0
 v_cmpx_ge_f32_e64 v15, 0
 v_cmpx_lt_f32_e64 v15, 1.0
 v_cmpx_ge_f32_e64 v11, 0
 v_cmpx_lt_f32_e64 v11, 1.0
 v_cmpx_ge_f32_e64 v12, 0
 v_cmpx_lt_f32_e64 v12, 1.0
 s_cbranch_execz compose_invalid
 // A static surface must match its own depth layer in the adjacent eye.
 // Otherwise an occluding foreground's tiny soft weight is normalized into
 // a full, wrong-layer MV. Only enforce that gate when the current raw MV
 // agrees with camera-only motion (within 0.25 native pixels). Object motion
 // keeps the soft-depth path, including real changes in object distance.
 // adjacent_xyw targets the actual N-1 raster, including its own jitter;
 // v11/v12 already include current_lens and target that same raster.
 v_mov_b32 v31, 0
 s_load_dword s16, s[0:1], 348
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s16, 1
 s_cbranch_scc0 compose_camera_classified
 s_load_dwordx8 s[4:11], s[0:1], 300
 s_load_dwordx4 s[12:15], s[0:1], 332
 s_waitcnt lgkmcnt(0)
 v_mad_f32 v22, 2.0, v9, -1.0
 v_mad_f32 v23, -2.0, v10, 1.0
 v_mad_f32 v24, s4, v22, s7
 v_mad_f32 v24, s5, v23, v24
 v_mad_f32 v24, s6, v5, v24
 v_mad_f32 v25, s8, v22, s11
 v_mad_f32 v25, s9, v23, v25
 v_mad_f32 v25, s10, v5, v25
 v_mad_f32 v26, s12, v22, s15
 v_mad_f32 v26, s13, v23, v26
 v_mad_f32 v26, s14, v5, v26
 v_cmp_gt_f32_e64 vcc, v26, 0
 v_cndmask_b32_e64 v31, 0, 1, vcc
 v_cmp_class_f32_e64 vcc, v26, 0x1f8
 v_cndmask_b32_e32 v31, 0, v31, vcc
 v_rcp_f32 v26, v26
 v_mul_f32 v24, v24, v26
 v_mul_f32 v25, v25, v26
 v_mad_f32 v24, 0.5, v24, 0.5
 v_mad_f32 v25, -0.5, v25, 0.5
 v_sub_f32 v24, v24, v11
 v_sub_f32 v25, v25, v12
 v_mul_f32 v24, 1920.0, v24
 v_mul_f32 v25, 1080.0, v25
 v_mul_f32 v24, v24, v24
 v_mad_f32 v24, v25, v25, v24
 v_cmp_le_f32_e64 vcc, v24, 0.0625
 v_cndmask_b32_e32 v31, 0, v31, vcc
compose_camera_classified:
 v_mad_f32 v18, 1920.0, v11, -0.5
 v_mad_f32 v19, 1080.0, v12, -0.5
 v_fract_f32 v16, v18
 v_fract_f32 v17, v19
 v_floor_f32 v18, v18
 v_floor_f32 v19, v19
 v_cvt_i32_f32 v18, v18
 v_cvt_i32_f32 v19, v19
 v_add_nc_u32 v20, 1, v18
 v_add_nc_u32 v21, 1, v19
 v_max_i32 v18, 0, v18
 v_max_i32 v19, 0, v19
 v_max_i32 v20, 0, v20
 v_max_i32 v21, 0, v21
 v_min_u32 v18, 1919, v18
 v_min_u32 v19, 1079, v19
 v_min_u32 v20, 1919, v20
 v_min_u32 v21, 1079, v21
 v_mov_b32 v26, 0
 v_mov_b32 v27, 0
 v_mov_b32 v28, 0
.macro sample x,y,right,bottom
 v_mul_lo_u32 v22, \y, 1920
 v_add_nc_u32 v22, \x, v22
 v_lshlrev_b32 v22, 3, v22
 global_load_dwordx2 v[24:25], v22, s[30:31] glc dlc
.if \right == 0
 v_sub_f32 v22, 1.0, v16
.else
 v_mov_b32 v22, v16
.endif
.if \bottom == 0
 v_sub_f32 v23, 1.0, v17
.else
 v_mov_b32 v23, v17
.endif
 v_mul_f32 v22, v22, v23
 s_waitcnt vmcnt(0)
 v_cmp_gt_f32_e64 vcc, v24, 0
 v_cndmask_b32_e32 v22, 0, v22, vcc
 v_cmp_le_f32_e64 vcc, v24, 1.0
 v_cndmask_b32_e32 v22, 0, v22, vcc
 // Predicted depth assumes a static world. Use it as a soft tap preference,
 // not an object-motion validity test: cars can change depth between frames.
 v_sub_f32 v23, v24, v13
 // Dynamic lanes retain the full finite depth range; camera-only lanes
 // discard the wrong layer locally and use the N->N-2 camera fallback.
 v_cmp_eq_u32_e64 vcc, v31, 0
 v_cndmask_b32_e64 v24, v15, 1.0, vcc
 v_cmp_le_f32_e64 vcc, |v23|, v24
 v_cndmask_b32_e32 v22, 0, v22, vcc
 v_cmp_gt_f32_e64 vcc, v22, 0
 v_cndmask_b32_e32 v23, 0, v23, vcc
 v_max_f32 v24, 0x3727c5ac, v15
 v_rcp_f32 v24, v24
 v_mul_f32 v23, v23, v24
 v_mad_f32 v23, v23, v23, 1.0
 v_rcp_f32 v23, v23
 v_mul_f32 v22, v22, v23
 v_cvt_f32_f16 v24, v25
 v_lshrrev_b32 v25, 16, v25
 v_cvt_f32_f16 v25, v25
 v_cmp_class_f32_e64 vcc, v24, 0x1f8
 v_cndmask_b32_e32 v22, 0, v22, vcc
 v_cmp_class_f32_e64 vcc, v25, 0x1f8
 v_cndmask_b32_e32 v22, 0, v22, vcc
 v_cmp_gt_f32_e64 vcc, v22, 0
 v_cndmask_b32_e32 v24, 0, v24, vcc
 v_cndmask_b32_e32 v25, 0, v25, vcc
 v_mad_f32 v27, v24, v22, v27
 v_mad_f32 v28, v25, v22, v28
 v_add_f32 v26, v22, v26
.endm
 sample v18,v19,0,0
 sample v20,v19,1,0
 sample v18,v21,0,1
 sample v20,v21,1,1
 // Keep an absolute confidence floor: otherwise normalization can promote
 // four unrelated foreground taps into a fully trusted background vector.
 // 1e-4 admits about 100x the former hard depth tolerance for a full tap.
 v_cmpx_gt_f32_e64 v26, 0x38d1b717
 s_cbranch_execz compose_invalid
 v_mov_b32 v1, v26
 v_rcp_f32 v26, v26
 v_mul_f32 v27, v27, v26
 v_mul_f32 v28, v28, v26
 v_mad_f32 v27, s34, v27, v11
 v_mad_f32 v28, s35, v28, v12
 v_add_f32 v27, s38, v27
 v_add_f32 v28, s39, v28
 // The N-2 endpoint may be offscreen and is still a valid motion vector.
 // Only N-1 is a texture lookup and must be inside the snapshot.
 v_sub_f32 v27, v27, v9
 v_sub_f32 v28, v28, v10
 v_sub_f32 v27, v27, s42
 v_sub_f32 v28, v28, s43
 v_rcp_f32 v22, s32
 v_rcp_f32 v23, s33
 v_mul_f32 v27, v27, v22
 v_mul_f32 v28, v28, v23
 v_cmpx_class_f32_e64 v27, 0x1f8
 v_cmpx_class_f32_e64 v28, 0x1f8
 v_cmpx_le_f32_e64 |v27|, 65504.0
 v_cmpx_le_f32_e64 |v28|, 65504.0
 v_mov_b32 v29, v27
 v_mov_b32 v30, v28
 // Retain absolute confidence as well as the normalized candidate. A tiny
 // weight must not turn an occluder's MV into a fully trusted second step.
 v_cmp_lt_f32_e64 vcc, v1, 1.0
 v_cndmask_b32_e64 v0, 1.0, v1, vcc
compose_invalid:
 s_mov_b64 exec, s[60:61]
 v_mov_b32 v16, v29
 v_mov_b32 v17, v30
 // Failed/uncertain two-segment matches receive the same-eye baseline.
 // Extrapolate only the finite first-step object residual over two ticks.
 // The same-eye camera baseline is already two ticks and stays unscaled.
 // A valid zero MV remains zero. Raw snapshots stay untouched.
 s_cmp_eq_u32 s53, 1
 s_cbranch_scc0 compose_store
 s_load_dword s16, s[0:1], 296
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s16, 1
 s_cbranch_scc0 compose_store
 v_cmpx_lt_f32_e64 v0, 1.0
 // Reverse-Z sky depth 0 is valid: homogeneous reprojection then uses
 // rotation, without inventing a finite distance or translation at infinity.
 v_cmpx_ge_f32_e64 v5, 0
 v_cmpx_le_f32_e64 v5, 1.0
 s_cbranch_execz compose_fallback_end
 s_load_dwordx8 s[4:11], s[0:1], 248
 s_load_dwordx4 s[12:15], s[0:1], 280
 s_waitcnt lgkmcnt(0)
 v_mad_f32 v22, 2.0, v9, -1.0
 v_mad_f32 v23, -2.0, v10, 1.0
 v_mad_f32 v11, s4, v22, s7
 v_mad_f32 v11, s5, v23, v11
 v_mad_f32 v11, s6, v5, v11
 v_mad_f32 v12, s8, v22, s11
 v_mad_f32 v12, s9, v23, v12
 v_mad_f32 v12, s10, v5, v12
 v_mad_f32 v14, s12, v22, s15
 v_mad_f32 v14, s13, v23, v14
 v_mad_f32 v14, s14, v5, v14
 v_cmpx_gt_f32_e64 v14, 0
 v_cmpx_class_f32_e64 v14, 0x1f8
 v_rcp_f32 v14, v14
 v_mul_f32 v11, v11, v14
 v_mul_f32 v12, v12, v14
 v_mad_f32 v11, 0.5, v11, 0.5
 v_mad_f32 v12, -0.5, v12, 0.5
 v_sub_f32 v11, v11, v9
 v_sub_f32 v12, v12, v10
 v_rcp_f32 v22, s32
 v_rcp_f32 v23, s33
 v_mul_f32 v11, v11, v22
 v_mul_f32 v12, v12, v23
 v_cmpx_class_f32_e64 v11, 0x1f8
 v_cmpx_class_f32_e64 v12, 0x1f8
 v_cmpx_le_f32_e64 |v11|, 65504.0
 v_cmpx_le_f32_e64 |v12|, 65504.0
 v_mov_b32 v29, v11
 v_mov_b32 v30, v12
 s_cbranch_execz compose_fallback_end
 // Sky MV is not necessarily defined. Invalid raw/matrix inputs retain
 // the finite camera baseline rather than contaminating it with NaNs.
 v_cmpx_gt_f32_e64 v5, 0
 v_cmpx_class_f32_e64 v7, 0x1f8
 v_cmpx_class_f32_e64 v8, 0x1f8
 s_cbranch_execz compose_fallback_end
 s_load_dword s16, s[0:1], 348
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s16, 1
 s_cbranch_scc0 compose_fallback_end
 s_load_dwordx8 s[4:11], s[0:1], 300
 s_load_dwordx4 s[12:15], s[0:1], 332
 s_waitcnt lgkmcnt(0)
 v_mad_f32 v22, 2.0, v9, -1.0
 v_mad_f32 v23, -2.0, v10, 1.0
 v_mad_f32 v11, s4, v22, s7
 v_mad_f32 v11, s5, v23, v11
 v_mad_f32 v11, s6, v5, v11
 v_mad_f32 v12, s8, v22, s11
 v_mad_f32 v12, s9, v23, v12
 v_mad_f32 v12, s10, v5, v12
 v_mad_f32 v14, s12, v22, s15
 v_mad_f32 v14, s13, v23, v14
 v_mad_f32 v14, s14, v5, v14
 v_cmpx_gt_f32_e64 v14, 0
 v_cmpx_class_f32_e64 v14, 0x1f8
 v_rcp_f32 v14, v14
 v_mul_f32 v11, v11, v14
 v_mul_f32 v12, v12, v14
 v_mad_f32 v11, 0.5, v11, 0.5
 v_mad_f32 v12, -0.5, v12, 0.5
 // First-step residual in actual N-1 raster UV. Both terms include that
 // raster's jitter, so do not subtract raster_delta again.
 v_mad_f32 v27, s32, v7, v9
 v_mad_f32 v28, s33, v8, v10
 v_add_f32 v27, s36, v27
 v_add_f32 v28, s37, v28
 v_sub_f32 v27, v27, v11
 v_sub_f32 v28, v28, v12
 // Missing object history: constant-velocity estimate, not recovered delta-Z.
 // Keep the existing 0.25-pixel camera-only tolerance so half-precision
 // camera/jitter residuals are not amplified as object motion.
 v_mul_f32 v22, 1920.0, v27
 v_mul_f32 v23, 1080.0, v28
 v_mul_f32 v14, v22, v22
 v_mad_f32 v14, v23, v23, v14
 v_cmp_le_f32_e64 vcc, v14, 0.0625
 v_cndmask_b32_e64 v14, 2.0, 1.0, vcc
 v_mul_f32 v27, v14, v27
 v_mul_f32 v28, v14, v28
 v_rcp_f32 v22, s32
 v_rcp_f32 v23, s33
 v_mad_f32 v27, v27, v22, v29
 v_mad_f32 v28, v28, v23, v30
 v_cmpx_class_f32_e64 v27, 0x1f8
 v_cmpx_class_f32_e64 v28, 0x1f8
 v_cmpx_le_f32_e64 |v27|, 65504.0
 v_cmpx_le_f32_e64 |v28|, 65504.0
 v_mov_b32 v29, v27
 v_mov_b32 v30, v28
compose_fallback_end:
 s_mov_b64 exec, s[60:61]
 // Full confidence preserves both real steps, including real zero motion.
 // Missing data uses twice the measured object residual; partial confidence
 // blends that estimate with the recovered two-step candidate.
 v_sub_f32 v16, v16, v29
 v_sub_f32 v17, v17, v30
 v_mad_f32 v29, v0, v16, v29
 v_mad_f32 v30, v0, v17, v30
compose_store:
 image_store v[29:30], v[2:3], s[20:27] dmask:3 dim:SQ_RSRC_IMG_2D
 s_waitcnt_vscnt null, 0
 // Publish only when both raw frame identities matched. Pixel disocclusions
 // fall back locally to same-eye camera motion without invalidating the field.
 s_cmp_eq_u32 s53, 1
 s_cbranch_scc0 compose_end
 s_load_dwordx2 s[40:41], s[0:1], 240
 s_waitcnt lgkmcnt(0)
 s_cmp_lg_u64 s[40:41], 0
 s_cbranch_scc0 compose_end
 s_cmp_lg_u64 s[54:55], 0
 s_cbranch_scc0 compose_end
 v_cmpx_eq_u32_e64 v2, 0
 v_cmpx_eq_u32_e64 v3, 0
 s_cbranch_execz compose_end
 v_mov_b32 v5, s54
 v_mov_b32 v6, s55
 v_mov_b32 v31, 0
 global_store_dwordx2 v31, v[5:6], s[40:41] glc
 s_waitcnt_vscnt null, 0
compose_end:
 s_endpgm

.org 0x2000
.global g6mf_restore
g6mf_restore:
 pixel
 s_cbranch_execz restore_end
 s_load_dwordx8 s[20:27], s[0:1], 64
 s_load_dwordx2 s[28:29], s[0:1], 96
 s_load_dwordx2 s[34:35], s[0:1], 208
 s_load_dwordx2 s[38:39], s[0:1], 240
 s_waitcnt lgkmcnt(0)
 s_cmp_lg_u64 s[34:35], 0
 s_cbranch_scc0 restore_end
 v_mov_b32 v31, 0xff0000
 global_load_dwordx2 v[5:6], v31, s[28:29] glc dlc
 s_waitcnt vmcnt(0)
 v_cmpx_eq_u64_e64 v[5:6], s[34:35]
 s_cbranch_execz restore_end
 global_load_dwordx2 v[5:6], v4, s[28:29] glc dlc
 s_waitcnt vmcnt(0)
 v_cvt_f32_f16 v7, v6
 v_lshrrev_b32 v8, 16, v6
 v_cvt_f32_f16 v8, v8
 image_store v[7:8], v[2:3], s[20:27] dmask:3 dim:SQ_RSRC_IMG_2D
 s_waitcnt_vscnt null, 0
 s_cmp_lg_u64 s[38:39], 0
 s_cbranch_scc0 restore_end
 v_cmpx_eq_u32_e64 v2, 0
 v_cmpx_eq_u32_e64 v3, 0
 s_cbranch_execz restore_end
 v_mov_b32 v5, s34
 v_mov_b32 v6, s35
 v_mov_b32 v31, 0
 global_store_dwordx2 v31, v[5:6], s[38:39] glc
 s_waitcnt_vscnt null, 0
restore_end:
 s_endpgm
