PHDRS { code PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS { . = 0; .text : { *(EXCLUDE_FILE (*native-query_*.o *native-aim*.o *native-pose_observer.o) .text*) } :code

 ASSERT(. <= 0x1bf00, "private camera trampoline overlap")
 .g6_viewport 0x1bf00 : { *(.g6_viewport) } :code
 ASSERT(. <= 0x1c000, "private executable pages overflow")
 .g6_config 0x1c000 : { *(.g6_config) } :data
 .g6_state 0x20000 : { *(.g6_state) } :data
 ASSERT(. <= 0x30000, "transport state overflow")
 .g6_history 0x30000 : { *(.g6_history) } :data
 .g6_assets : { *(EXCLUDE_FILE (*native-query_*.o) .g6_assets) *(EXCLUDE_FILE (*native-vrik.o *native-vrik_native.o *native-observer.o *native-query_*.o *native-aim*.o *native-pose_observer.o) .rodata*) *native-history_motion.o(.rodata*) *native-history_sr_motion.o(.rodata*) } :data
 .data : { *(.data*) } :data .bss : { *(.bss*) *(COMMON) } :data

 .g6_bvh_observer ALIGN(16) : { *(.g6_bvh_observer) } :data
 .g6_extension_gate : { *(.g6_extension_gate) } :data
 g6v_initial_end = .;
 ASSERT(. <= 0x44000, "old data and BVH observer overflow")
 .g6_vrik_code 0x44000 : {
   *(.g6_vrik_code*) *(.g6_vrik_rodata*) *(.g6_aim_code*) *(.g6_pose_observer_code*) *(.g6_pose_observer_rodata*)
   *native-vrik.o(.rodata*) *native-vrik_native.o(.rodata*) *native-observer.o(.rodata*)
   *native-query_*.o(.text* .rodata* .g6_assets*) *native-aim*.o(.text* .rodata*) *native-pose_observer.o(.text* .rodata*)
 } :code
 ASSERT(. <= 0x54000, "VRIK executable pages overflow")
 .g6_vrik_data 0x54000 : { *(.g6_vrik_data*) } :data
 .g6_vrik_state : { *(.g6_vrik_state*) } :data
 .g6_aim_data : { *(.g6_aim_data*) } :data
 .g6_pose_observer : { *(.g6_pose_observer) } :data
 .g6_bvh_query : { *(.g6_bvh_query) } :data
 .g6_data_mode : { *(.g6_data_mode) } :data
 ASSERT(. <= 0x80000, "VRIK state overflow")
 .g6_vrik_shadow_state 0x80000 : { *(.g6_vrik_shadow_state) } :data
 ASSERT(. <= 0xa0000, "VRIK shadow scratch overflow")
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }
