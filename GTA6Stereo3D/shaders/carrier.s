.macro read_depth
 image_load v8, v[18:19], s[4:11] dmask:0x1 dim:SQ_RSRC_IMG_2D
 s_waitcnt vmcnt(0)
 // Round the discarded seven bits to nearest/even, including exponent carry.
 v_lshrrev_b32 v20, 7, v8
 v_and_b32 v20, 1, v20
 v_add_nc_u32 v21, 63, v8
 v_add_nc_u32 v21, v20, v21
 v_lshrrev_b32 v24, 7, v21
 v_cmp_lt_u32 vcc, v24, 0xff0000
 v_cndmask_b32 v24, 0xffffff, v24, vcc
 v_cmp_le_u32 vcc, v8, 0x7f7fffff
 v_cndmask_b32 v24, 0xffffff, v24, vcc
 // Both signs of zero become +0. Other negatives and nonfinite values invalid.
 v_and_b32 v20, 0x7fffffff, v8
 v_cmp_eq_u32 vcc, v20, 0
 v_cndmask_b32 v24, v24, 0, vcc
.endm
.macro read_motion
 image_load v[8:9], v[18:19], s[12:19] dmask:0x3 dim:SQ_RSRC_IMG_2D
 s_waitcnt vmcnt(0)
 v_cvt_pkrtz_f16_f32 v25, v8, v9
.endm
.macro adler_byte word,shift,weight
 v_lshrrev_b32 v20, \shift, \word
 v_and_b32 v20, 255, v20
 v_add_nc_u32 v28, v28, v20
 v_mul_lo_u32 v20, v20, \weight
 v_add_nc_u32 v29, v29, v20
.endm
.macro modulo65521 reg
 // 2^16 == 15 (mod 65521); two folds and one subtraction cover uint32.
 v_lshrrev_b32 v20, 16, \reg
 v_and_b32 \reg, 65535, \reg
 v_mul_lo_u32 v20, v20, 15
 v_add_nc_u32 \reg, \reg, v20
 v_lshrrev_b32 v20, 16, \reg
 v_and_b32 \reg, 65535, \reg
 v_mul_lo_u32 v20, v20, 15
 v_add_nc_u32 \reg, \reg, v20
 v_sub_nc_u32 v20, \reg, 65521
 v_cmp_ge_u32 vcc, \reg, 65521
 v_cndmask_b32 \reg, \reg, v20, vcc
.endm

.macro read_record
 s_or_b32 s50, s48, s49
 s_cmp_lg_u32 s50, 0
 s_cbranch_scc0 live_record\@
 // A padded 8-byte wire record is frozen by the reserved TAA dispatch.
 // Clamp the final cross-record lookup; stream_bits replaces it with the
 // first checksum word when the 56-bit payload reaches its exact end.
 v_min_u32 v18, v10, 2073599
 v_lshlrev_b32 v18, 3, v18
 global_load_dwordx2 v[24:25], v18, s[48:49] glc
 s_waitcnt vmcnt(0)
 s_branch record_done\@
live_record\@:
 v_mul_hi_u32 v19, v10, 2236963
 v_mul_lo_u32 v18, v19, 1920
 v_sub_nc_u32 v18, v10, v18
 read_depth
 read_motion
record_done\@:
.endm
// Stream bit address v4 -> low ten bits v15; v2/v3 and v40+ are preserved.
.macro stream_bits limit=116405888
 v_mov_b32 v15, 0
 s_mov_b64 s[40:41], exec
 v_cmp_lt_u32 vcc, v4, 116121600
 s_and_b64 exec, exec, vcc
 s_cbranch_execz extra\@
 v_lshrrev_b32 v5, 3, v4
 v_mul_hi_u32 v10, v5, 0x24924925
 v_sub_nc_u32 v11, v5, v10
 v_lshrrev_b32 v11, 1, v11
 v_add_nc_u32 v10, v10, v11
 v_lshrrev_b32 v10, 2, v10
 v_mul_lo_u32 v11, v10, 56
 v_sub_nc_u32 v11, v4, v11
 s_load_dwordx8 s[4:11], s[26:27], 0x80
 s_load_dwordx8 s[12:19], s[26:27], 0xa0
 s_waitcnt lgkmcnt(0)
 read_record
 v_lshlrev_b32 v20, 24, v25
 v_or_b32 v24, v24, v20
 v_lshrrev_b32 v25, 8, v25
 v_lshrrev_b64 v[28:29], v11, v[24:25]
 v_mov_b32 v15, v28
 v_cmp_gt_u32 vcc, v11, 46
 s_and_b64 exec, exec, vcc
 s_cbranch_execz extra\@
 v_mov_b32 v30, v15
 v_sub_nc_u32 v31, 56, v11
 v_add_nc_u32 v10, 1, v10
 read_record
 s_mov_b64 s[42:43], exec
 v_cmp_eq_u32 vcc, v10, 2073600
 s_and_b64 exec, exec, vcc
 s_cbranch_execz next_record\@
 s_load_dwordx2 s[44:45], s[26:27], 0x680
 v_mov_b32 v5, 0
 s_waitcnt lgkmcnt(0)
 global_load_dword v24, v5, s[44:45]
 s_waitcnt vmcnt(0)
next_record\@:
 s_mov_b64 exec, s[42:43]
 v_lshlrev_b32 v24, v31, v24
 v_or_b32 v15, v30, v24
extra\@:
 s_mov_b64 exec, s[40:41]
 v_cmp_ge_u32 vcc, v4, 116121600
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v4, \limit
 s_and_b64 exec, exec, vcc
 s_cbranch_execz done\@
 s_load_dwordx2 s[44:45], s[26:27], 0x680
 v_sub_nc_u32 v5, v4, 116121600
 v_lshrrev_b32 v6, 5, v5
 v_lshlrev_b32 v6, 2, v6
 v_and_b32 v5, 31, v5
 s_waitcnt lgkmcnt(0)
 global_load_dwordx2 v[24:25], v6, s[44:45]
 s_waitcnt vmcnt(0)
 v_lshrrev_b64 v[28:29], v5, v[24:25]
 v_mov_b32 v15, v28
done\@:
 s_mov_b64 exec, s[40:41]
 v_and_b32 v15, 1023, v15
.endm

.text
.globl g6t_encode
.p2align 8
g6t_encode:
 s_mov_b64 s[26:27], s[0:1]
 s_load_dwordx2 s[48:49], s[26:27], 0x40
 s_waitcnt lgkmcnt(0)
 // S_SUB_U32 overwrites SCC with borrow. Compare AFTER subtraction so the
 // mixed/data workgroup selection is based on the original group index.
 s_sub_u32 s37, s2, 480
 s_cmp_ge_u32 s2, 480
 s_cselect_b32 s36, 1, 0
 s_cselect_b32 s2, s37, s2
 s_lshl_b32 s2, s2, 3
 s_lshl_b32 s3, s3, 3
 v_add_nc_u32 v2, s2, v0
 v_add_nc_u32 v3, s3, v1
 s_mov_b64 s[24:25], exec
 s_cmp_eq_u32 s36, 1
 s_cbranch_scc1 data_pixels
 v_cmp_ge_u32_e64 s[34:35], v2, 1924
 v_cmp_ge_u32 vcc, v3, 1082
 s_or_b64 s[34:35], s[34:35], vcc
 s_and_b64 exec, exec, s[34:35]
 s_mov_b64 s[24:25], exec
data_pixels:
 s_cbranch_execz finish
 v_mov_b32 v40, 0
 v_mov_b32 v41, 0
 v_cmp_lt_u32_e64 s[34:35], v3, 2128
 s_and_b64 exec, exec, s[34:35]
 s_cbranch_execz footer
 v_mul_lo_u32 v4, v3, 3840
 v_add_nc_u32 v4, v4, v2
 s_cmp_eq_u32 s36, 0
 s_cbranch_scc0 data_index
 v_mul_lo_u32 v5, v3, 1916
 v_add_nc_u32 v5, v5, v2
 v_sub_nc_u32 v5, v5, 1924
 v_sub_nc_u32 v4, v4, 2081768
 v_cmp_lt_u32 vcc, v3, 1082
 v_cndmask_b32 v4, v4, v5, vcc
 s_branch index_ready
data_index:
 v_add_nc_u32 v4, v4, 6089752
index_ready:
 v_mul_lo_u32 v4, v4, 7
 stream_bits
 v_and_b32 v40, 127, v15
 // Independent chroma cell stream, in the same frame/row order.
 v_lshrrev_b32 v4, 2, v2
 v_lshrrev_b32 v5, 1, v3
 v_mul_lo_u32 v6, v5, 960
 v_add_nc_u32 v4, v4, v6
 s_cmp_eq_u32 s36, 0
 s_cbranch_scc0 uv_data
 v_mul_lo_u32 v6, v5, 479
 v_lshrrev_b32 v7, 2, v2
 v_add_nc_u32 v6, v6, v7
 v_sub_nc_u32 v6, v6, 481
 v_sub_nc_u32 v4, v4, 260221
 v_cmp_lt_u32 vcc, v5, 541
 v_cndmask_b32 v4, v4, v6, vcc
 s_branch uv_index
uv_data:
 v_add_nc_u32 v4, v4, 761219
uv_index:
 v_mul_lo_u32 v4, v4, 10
 v_add_nc_u32 v4, v4, 99828904
 stream_bits
 v_mov_b32 v41, v15
footer:
 s_andn2_b64 exec, s[24:25], s[34:35]
 s_cbranch_execz store
 v_lshrrev_b32 v40, 2, v2
 v_and_b32 v40, 127, v40
 v_cmp_lt_u32 vcc, v3, 2132
 v_cndmask_b32 v40, 0, v40, vcc
 v_mov_b32 v41, 528
 v_cmp_ge_u32 vcc, v3, 2132
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v3, 2148
 s_and_b64 exec, exec, vcc
 s_cbranch_execz header
 v_lshrrev_b32 v5, 2, v2
 v_lshrrev_b32 v6, 1, v3
 v_mul_lo_u32 v7, v5, 7
 v_mul_lo_u32 v8, v6, 11
 v_add_nc_u32 v7, v7, v8
 v_and_b32 v7, 31, v7
 v_lshlrev_b32 v7, 5, v7
 v_and_b32 v5, 31, v5
 v_or_b32 v41, v5, v7
 v_mul_lo_u32 v5, v2, 13
 v_mul_lo_u32 v6, v6, 71
 v_add_nc_u32 v5, v5, v6
 v_mul_lo_u32 v5, v5, 31337
 v_lshrrev_b32 v5, 8, v5
 v_and_b32 v40, 127, v5
header:
 s_mov_b64 exec, s[24:25]
 v_cmp_ge_u32 vcc, v3, 2148
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v3, 2150
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v2, 3072
 s_and_b64 exec, exec, vcc
 s_cbranch_execz tag
 v_lshrrev_b32 v5, 1, v2
 v_and_b32 v5, 511, v5
 v_and_b32 v6, 7, v5
 v_lshrrev_b32 v5, 3, v5
 v_add_nc_u32 v5, v5, 0x100
 global_load_ubyte v40, v5, s[26:27]
 s_waitcnt vmcnt(0)
 v_lshrrev_b32 v40, v6, v40
 v_and_b32 v40, 1, v40
 v_mul_lo_u32 v40, v40, 127
tag:
 s_mov_b64 exec, s[24:25]
 v_cmp_ge_u32 vcc, v3, 2156
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v3, 2160
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v2, 3072
 s_and_b64 exec, exec, vcc
 s_cbranch_execz store
 v_lshrrev_b32 v5, 1, v2
 v_and_b32 v5, 511, v5
 v_and_b32 v6, 7, v5
 v_lshrrev_b32 v5, 3, v5
 v_sub_nc_u32 v7, v3, 2156
 v_lshrrev_b32 v7, 1, v7
 v_lshlrev_b32 v7, 6, v7
 v_add_nc_u32 v5, v7, v5
 s_cmp_eq_u32 s36, 1
 s_mov_b32 s37, 0x1c0
 s_cselect_b32 s37, 0x140, s37
 v_add_nc_u32 v5, s37, v5
 global_load_ubyte v40, v5, s[26:27]
 s_waitcnt vmcnt(0)
 v_lshrrev_b32 v40, v6, v40
 v_and_b32 v40, 1, v40
 v_mul_lo_u32 v40, v40, 127
store:
 s_mov_b64 exec, s[24:25]
 v_cvt_f32_u32 v4, v40
 v_mul_f32 v4, 0x3ba5214d, v4
 v_add_f32 v4, 0x3e3851ec, v4
 v_and_b32 v8, 31, v41
 v_lshrrev_b32 v9, 5, v41
 v_cvt_f32_u32 v8, v8
 v_cvt_f32_u32 v9, v9
 v_mul_f32 v8, 0x3b9e8e0a, v8
 v_mul_f32 v9, 0x3b9e8e0a, v9
 v_add_f32 v8, 0xbd99999a, v8
 v_add_f32 v9, 0xbd99999a, v9
 s_load_dword s46, s[26:27], 0x138
 s_waitcnt lgkmcnt(0)
 s_cmp_eq_u32 s46, 2
 s_cbranch_scc1 bt709
 v_mul_f32 v12, 0x3fbcbfb1, v9
 v_mul_f32 v13, 0xbe28809d, v8
 v_mul_f32 v14, 0xbf124433, v9
 v_add_f32 v13, v13, v14
 v_mul_f32 v14, 0x3ff0d1b7, v8
 s_branch matrix_done
bt709:
 v_mul_f32 v12, 0x3fc9930c, v9
 v_mul_f32 v13, 0xbe3fd1ef, v8
 v_mul_f32 v14, 0xbeefadfc, v9
 v_add_f32 v13, v13, v14
 v_mul_f32 v14, 0x3fed844d, v8
matrix_done:
 v_add_f32 v12, v4, v12
 v_add_f32 v13, v4, v13
 v_add_f32 v14, v4, v14
 v_mov_b32 v15, 1.0
 s_cmp_eq_u32 s36, 1
 s_cbranch_scc0 store_mixed
 s_load_dwordx8 s[4:11], s[26:27], 0
 s_branch store_ready
store_mixed:
 s_load_dwordx8 s[4:11], s[26:27], 0x20
store_ready:
 s_waitcnt lgkmcnt(0)
 image_store v[12:15], v[2:3], s[4:11] dmask:0xf dim:SQ_RSRC_IMG_2D
finish:
 s_endpgm

.org 0x2000
.globl g6t_checks
g6t_checks:
 s_mov_b64 s[26:27], s[0:1]
 s_load_dwordx2 s[48:49], s[26:27], 0x40
 s_lshl_b32 s2, s2, 6
 v_lshlrev_b32 v10, 3, v1
 v_add_nc_u32 v10, v10, v0
 v_add_nc_u32 v10, s2, v10
 v_cmp_lt_u32 vcc, v10, 8100
 s_and_b64 exec, exec, vcc
 v_mov_b32 v40, v10
 v_lshlrev_b32 v10, 8, v10
 s_load_dwordx8 s[4:11], s[26:27], 0x80
 s_load_dwordx8 s[12:19], s[26:27], 0xa0
 s_load_dwordx2 s[44:45], s[26:27], 0x680
 s_load_dword s51, s[26:27], 0x134
 s_load_dwordx8 s[52:59], s[26:27], 0x60
 s_waitcnt lgkmcnt(0)
 // Match the native HDR UI sampler, including filtering and addressing.
 s_mov_b32 s60, 0x92
 s_mov_b32 s61, 0x00fff000
 s_mov_b32 s62, 0x05000000
 s_mov_b32 s63, 0
 v_mov_b32 v28, 1
 v_mov_b32 v29, 0
 s_mov_b32 s38, 256
check_loop:
 read_record
 s_and_b32 s46, s51, 1
 s_cbranch_scc0 ui_done
 // Graphics completion precedes this dispatch; graphics waits for our
 // completion before the surface can be reused. Freeze alpha coverage once
 // before Adler, so payload and checks never sample separate UI versions.
 v_mul_hi_u32 v19, v10, 2236963
 v_mul_lo_u32 v18, v19, 1920
 v_sub_nc_u32 v18, v10, v18
 v_cvt_f32_u32 v12, v18
 v_cvt_f32_u32 v13, v19
 v_add_f32 v12, 0.5, v12
 v_add_f32 v13, 0.5, v13
 v_mul_f32 v12, 0x3a088889, v12
 v_mul_f32 v13, 0x3a72b9d6, v13
 image_sample_lz v12, v[12:13], s[52:59], s[60:63] dmask:0x8 dim:SQ_RSRC_IMG_2D
 s_waitcnt vmcnt(0)
 v_cmp_le_u32 vcc, v24, 0x7f0000
 v_cndmask_b32 v24, 0x7fffff, v24, vcc
 v_cmp_gt_f32 vcc, v12, 0.0
 v_cndmask_b32 v14, 0, 0x800000, vcc
 v_or_b32 v24, v24, v14
 v_lshlrev_b32 v18, 3, v10
 global_store_dword v18, v24, s[48:49] glc
ui_done:
 v_mul_lo_u32 v20, v28, 7
 v_add_nc_u32 v29, v29, v20
 adler_byte v24,0,7
 adler_byte v24,8,6
 adler_byte v24,16,5
 adler_byte v25,0,4
 adler_byte v25,8,3
 adler_byte v25,16,2
 adler_byte v25,24,1
 v_add_nc_u32 v10, 1, v10
 s_sub_u32 s38, s38, 1
 s_cmp_lg_u32 s38, 0
 s_cbranch_scc1 check_loop
 modulo65521 v28
 modulo65521 v29
 v_lshlrev_b32 v29, 16, v29
 v_or_b32 v28, v28, v29
 v_lshlrev_b32 v40, 2, v40
 global_store_dword v40, v28, s[44:45]
 s_and_b32 s46, s51, 2
 s_cbranch_scc0 checks_finished
 // Each lane owns one 256-pixel block and writes its 32 bytes and Adler-32.
 s_load_dwordx2 s[48:49], s[26:27], 0x688
 v_lshlrev_b32 v10, 6, v40
 v_mul_lo_u32 v40, v40, 9
 v_add_nc_u32 v40, 35536, v40
 v_add_nc_u32 v36, 291600, v40
 v_mov_b32 v28, 1
 v_mov_b32 v29, 0
 v_mov_b32 v32, 1
 v_mov_b32 v33, 0
 s_mov_b32 s38, 32
 s_waitcnt lgkmcnt(0)
ped_block_loop:
 global_load_dwordx2 v[24:25], v10, s[48:49] glc
 s_waitcnt vmcnt(0)
 // Pack the two class bits from eight pixels into independent LSB-first bytes.
 v_lshrrev_b32 v34, 1, v24
 v_lshrrev_b32 v35, 1, v25
 v_and_b32 v24, 0x01010101, v24
 v_and_b32 v25, 0x01010101, v25
 v_and_b32 v34, 0x01010101, v34
 v_and_b32 v35, 0x01010101, v35
 v_mul_lo_u32 v34, 0x01020408, v34
 v_mul_lo_u32 v35, 0x01020408, v35
 v_lshrrev_b32 v34, 24, v34
 v_lshrrev_b32 v35, 24, v35
 v_lshl_or_b32 v34, v35, 4, v34
 global_store_byte v36, v34, s[44:45]
 v_add_nc_u32 v32, v32, v34
 v_add_nc_u32 v33, v33, v32
 v_add_nc_u32 v36, 1, v36
 v_mul_lo_u32 v24, 0x01020408, v24
 v_mul_lo_u32 v25, 0x01020408, v25
 v_lshrrev_b32 v24, 24, v24
 v_lshrrev_b32 v25, 24, v25
 v_lshl_or_b32 v24, v25, 4, v24
 global_store_byte v40, v24, s[44:45]
 v_add_nc_u32 v28, v28, v24
 v_add_nc_u32 v29, v29, v28
 v_add_nc_u32 v10, 8, v10
 v_add_nc_u32 v40, 1, v40
 s_sub_u32 s38, s38, 1
 s_cmp_lg_u32 s38, 0
 s_cbranch_scc1 ped_block_loop
 modulo65521 v29
 v_lshl_or_b32 v28, v29, 16, v28
 global_store_dword v40, v28, s[44:45]
 modulo65521 v33
 v_lshl_or_b32 v32, v33, 16, v32
 global_store_dword v36, v32, s[44:45]
checks_finished:
 s_waitcnt_vscnt null, 0
 s_endpgm

.org 0x2800
.globl g6t_stage_color
g6t_stage_color:
 s_lshl_b32 s2, s2, 3
 s_lshl_b32 s3, s3, 3
 v_add_nc_u32 v2, s2, v0
 v_add_nc_u32 v3, s3, v1
 v_cmp_lt_u32 vcc, v2, 1924
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v3, 1082
 s_and_b64 exec, exec, vcc
 s_load_dwordx8 s[4:11], s[0:1], 0x20
 s_load_dwordx8 s[12:19], s[0:1], 0x0
 v_min_u32 v4, v2, 1919
 v_min_u32 v5, v3, 1079
 v_lshlrev_b32 v4, 1, v4
 v_lshlrev_b32 v5, 1, v5
 s_waitcnt lgkmcnt(0)
 image_load v[8:11], v[4:5], s[4:11] dmask:0xf dim:SQ_RSRC_IMG_2D
 s_waitcnt vmcnt(0)
 image_store v[8:11], v[2:3], s[12:19] dmask:0xf dim:SQ_RSRC_IMG_2D
 s_endpgm

.org 0x2c00
.globl g6t_copy_color
g6t_copy_color:
 s_lshl_b32 s2, s2, 3
 s_lshl_b32 s3, s3, 3
 v_add_nc_u32 v2, s2, v0
 v_add_nc_u32 v3, s3, v1
 v_cmp_lt_u32 vcc, v2, 1924
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v3, 1082
 s_and_b64 exec, exec, vcc
 s_load_dwordx8 s[4:11], s[0:1], 0x0
 s_load_dwordx8 s[12:19], s[0:1], 0x20
 v_min_u32 v4, v2, 1919
 v_min_u32 v5, v3, 1079
 s_waitcnt lgkmcnt(0)
 image_load v[8:11], v[4:5], s[4:11] dmask:0xf dim:SQ_RSRC_IMG_2D
 s_waitcnt vmcnt(0)
 image_store v[8:11], v[2:3], s[12:19] dmask:0xf dim:SQ_RSRC_IMG_2D
 s_endpgm

.org 0x3000
.globl g6t_marker
g6t_marker:
 s_mov_b64 s[26:27], s[0:1]
 s_lshl_b32 s2, s2, 3
 v_add_nc_u32 v2, s2, v0
 v_add_nc_u32 v3, 2156, v1
 v_cmp_lt_u32 vcc, v1, 4
 s_and_b64 exec, exec, vcc
 v_lshrrev_b32 v5, 1, v2
 v_and_b32 v5, 511, v5
 v_and_b32 v6, 7, v5
 v_lshrrev_b32 v5, 3, v5
 v_lshrrev_b32 v7, 1, v1
 v_lshlrev_b32 v7, 6, v7
 v_add_nc_u32 v5, v7, v5
 v_add_nc_u32 v5, v5, 0x1c0
 global_load_ubyte v8, v5, s[26:27]
 s_waitcnt vmcnt(0)
 v_lshrrev_b32 v8, v6, v8
 v_and_b32 v8, 1, v8
 v_cvt_f32_u32 v8, v8
 v_mov_b32 v9, v8
 v_mov_b32 v10, v8
 v_mov_b32 v11, 1.0
 s_load_dwordx8 s[4:11], s[26:27], 0x20
 s_waitcnt lgkmcnt(0)
 image_store v[8:11], v[2:3], s[4:11] dmask:0xf dim:SQ_RSRC_IMG_2D
 s_endpgm

.org 0x3400
.globl g6t_rgb
g6t_rgb:
 s_mov_b64 s[26:27], s[0:1]
 s_load_dwordx2 s[48:49], s[26:27], 0x40
 s_lshl_b32 s2, s2, 3
 s_lshl_b32 s3, s3, 3
 v_add_nc_u32 v2, s2, v0
 v_add_nc_u32 v3, s3, v1
 v_cmp_ge_u32_e64 s[34:35], v2, 1924
 v_cmp_ge_u32 vcc, v3, 1082
 s_or_b64 s[34:35], s[34:35], vcc
 s_and_b64 exec, exec, s[34:35]
 s_mov_b64 s[24:25], exec
 s_cbranch_execz rgb_finish
 v_mov_b32 v43, 0
 v_mov_b32 v44, 0
 v_mov_b32 v45, 0
 v_cmp_lt_u32_e64 s[34:35], v3, 2128
 s_and_b64 exec, exec, s[34:35]
 s_cbranch_execz rgb_footer
 v_mul_lo_u32 v4, v3, 3840
 v_add_nc_u32 v4, v4, v2
 v_sub_nc_u32 v4, v4, 2081768
 v_mul_lo_u32 v5, v3, 1916
 v_add_nc_u32 v5, v5, v2
 v_sub_nc_u32 v5, v5, 1924
 v_cmp_lt_u32 vcc, v3, 1082
 v_cndmask_b32 v4, v4, v5, vcc
 v_mul_lo_u32 v42, v4, 21
 s_load_dword s46, s[26:27], 0x134
 s_waitcnt lgkmcnt(0)
 s_and_b32 s50, s46, 2
 s_mov_b32 s47, 118738688
 s_mov_b32 s50, 116405888
 s_cselect_b32 s47, s47, s50
 s_and_b32 s50, s46, 4
 s_mov_b32 s50, 121071488
 s_cselect_b32 s47, s50, s47
 v_add_nc_u32 v4, 0, v42
 stream_bits s47
 v_and_b32 v43, 127, v15
 v_add_nc_u32 v4, 7, v42
 stream_bits s47
 v_and_b32 v44, 127, v15
 v_add_nc_u32 v4, 14, v42
 stream_bits s47
 v_and_b32 v45, 127, v15
rgb_footer:
 s_andn2_b64 exec, s[24:25], s[34:35]
 s_cbranch_execz rgb_store
 v_lshrrev_b32 v5, 2, v2
 v_and_b32 v5, 127, v5
 // Independent R/G/B ramps: other channels stay at symbol 64.
 v_mov_b32 v43, 64
 v_mov_b32 v44, 64
 v_mov_b32 v45, 64
 v_cmp_lt_u32 vcc, v3, 2132
 v_cndmask_b32 v43, v43, v5, vcc
 v_cmp_ge_u32 vcc, v3, 2132
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v3, 2136
 s_and_b64 exec, exec, vcc
 v_mov_b32 v44, v5
 s_andn2_b64 exec, s[24:25], s[34:35]
 v_cmp_ge_u32 vcc, v3, 2136
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v3, 2140
 s_and_b64 exec, exec, vcc
 v_mov_b32 v45, v5
 // Triplicated grayscale header at 2148, tag at 2156..2159.
 s_andn2_b64 exec, s[24:25], s[34:35]
 v_cmp_ge_u32 vcc, v3, 2148
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v3, 2150
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v2, 3072
 s_and_b64 exec, exec, vcc
 s_cbranch_execz rgb_tag
 v_lshrrev_b32 v5, 1, v2
 v_and_b32 v5, 511, v5
 v_and_b32 v6, 7, v5
 v_lshrrev_b32 v5, 3, v5
 v_add_nc_u32 v5, v5, 0x100
 global_load_ubyte v7, v5, s[26:27]
 s_waitcnt vmcnt(0)
 v_lshrrev_b32 v7, v6, v7
 v_and_b32 v7, 1, v7
 v_mul_lo_u32 v43, v7, 127
 v_mov_b32 v44, v43
 v_mov_b32 v45, v43
rgb_tag:
 s_andn2_b64 exec, s[24:25], s[34:35]
 v_cmp_ge_u32 vcc, v3, 2156
 s_and_b64 exec, exec, vcc
 v_cmp_lt_u32 vcc, v2, 3072
 s_and_b64 exec, exec, vcc
 s_cbranch_execz rgb_store
 v_lshrrev_b32 v5, 1, v2
 v_and_b32 v5, 511, v5
 v_and_b32 v6, 7, v5
 v_lshrrev_b32 v5, 3, v5
 v_sub_nc_u32 v7, v3, 2156
 v_lshrrev_b32 v7, 1, v7
 v_lshlrev_b32 v7, 6, v7
 v_add_nc_u32 v5, v7, v5
 v_add_nc_u32 v5, v5, 0x1c0
 global_load_ubyte v7, v5, s[26:27]
 s_waitcnt vmcnt(0)
 v_lshrrev_b32 v7, v6, v7
 v_and_b32 v7, 1, v7
 v_mul_lo_u32 v43, v7, 127
 v_mov_b32 v44, v43
 v_mov_b32 v45, v43
rgb_store:
 s_mov_b64 exec, s[24:25]
 v_cvt_f32_u32 v12, v43
 v_cvt_f32_u32 v13, v44
 v_cvt_f32_u32 v14, v45
 v_mul_f32 v12, 0x3c010204, v12
 v_mul_f32 v13, 0x3c010204, v13
 v_mul_f32 v14, 0x3c010204, v14
 v_mov_b32 v15, 1.0
 s_load_dwordx8 s[4:11], s[26:27], 0x20
 s_waitcnt lgkmcnt(0)
 image_store v[12:15], v[2:3], s[4:11] dmask:0xf dim:SQ_RSRC_IMG_2D
rgb_finish:
 s_endpgm
