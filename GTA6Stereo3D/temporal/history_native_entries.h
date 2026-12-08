#pragma once
/* Seed entry's RAX is dead until 6704CC2. Dispatch's original call clobbers
   caller-saved registers. Each patch consists of whole instructions. */
#define G6N_HISTORY_ENTRIES(X) \
 X(1,"gi-history-seed",g6n_hist_gi_seed,0x6704c9dull,0x6704cadull,"\xc5\xfa\x10\x05\x6b\x81\x97\x03\xc5\xfa\x59\x0d\xa3\xb1\x0e\x05") \
 X(2,"gi-temporal-dispatch",g6n_hist_gi_dispatch,0x670e7f2ull,0x670e800ull,"\x83\xfa\x01\x83\xd2\x03\xc1\xea\x02\xe8\x80\x23\x61\xfa") \
 X(3,"sr-history-submit",g6n_hist_sr_submit,0x6733e9aull,0x6733ea9ull,"\x4c\x8b\xbb\x18\x21\x01\x00\x41\x8b\x07\xa9\x00\x00\x00\x0c") \
 X(4,"gi-constant-upload",g6n_hist_gi_upload,0x6704dd8ull,0x6704de8ull,"\x48\xc7\x42\x10\x20\x02\x00\x00\x48\xc7\x46\x18\xff\xff\xff\xff") \
 X(5,"sr-temporal-dispatch",g6n_hist_sr_dispatch,0xd22b5bull,0xd22b68ull,"\x41\xc6\x86\x24\x21\x01\x00\x01\xe8\x48\x11\x00\x00") \
 X(6,"sr-constant-upload",g6n_hist_sr_upload,0x672d26eull,0x672d27eull,"\x48\xc7\x42\x10\x40\x03\x00\x00\x48\xc7\x46\x18\xff\xff\xff\xff")
void g6n_hist_gi_seed(void);
void g6n_hist_gi_dispatch(void);
void g6n_hist_sr_submit(void);
/* RCX points to the finished 544B CPU payload. RAX is dead until the
   6704DEC native call; the two displaced stores neither use it nor flags. */
void g6n_hist_gi_upload(void);
/* The wrapper rereads the proven TLS[-11F4] role: the installer's absolute
   jump clobbers RAX, so the incoming EAX role is not available in the stub. */
void g6n_hist_sr_dispatch(void);
void g6n_hist_sr_upload(void);
