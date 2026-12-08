#pragma once
/* Execute-only native code requires 50 48 B8 <absolute target> FF E0
   (push rax; movabs rax,target; jmp rax), 13 bytes + NOP padding.
   Each module entry first pops RAX, restoring its original value and RSP.
   Do not use an inline FF25 data read on the native code page. */
#define G6MB_ENTRIES(X) \
 X(0,"motion-blur-common-strength",g6n_motion_blur_common,0x3c38a89ull,0x3c38a9dull,"\xc5\xfa\x11\x84\x24\xa0\x03\x00\x00\xc7\x84\x24\xac\x03\x00\x00\x00\x00\x00\x00") \
 X(1,"motion-blur-dedicated-strength",g6n_motion_blur_dedicated,0x3c46680ull,0x3c46690ull,"\xc5\xf8\x11\x84\x24\x20\x15\x00\x00\x74\x05\xe8\x70\x99\x7b\xfc")
void g6n_motion_blur_common(void);
void g6n_motion_blur_dedicated(void);
