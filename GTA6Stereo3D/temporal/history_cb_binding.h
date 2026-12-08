#ifndef G6_HISTORY_CB_BINDING_H
#define G6_HISTORY_CB_BINDING_H
#include <stdint.h>

enum {
    G6CB_BYTES=480, G6CB_DESCRIPTOR_BYTES=64, G6CB_SLOT_COUNT=408,
    G6CB_DIRTY=0x20, G6CB_POINTERS=0x5540, G6CB_LENGTHS=0x7080,
    G6CB_DESCRIPTORS=0x73c0, G6CB_POOLS=0xdac0, G6CB_ARENA=0x12610
};
/* Verified native System V entry points. retain (894f350) ignores its first
   argument. replace (d308d0) releases the previous slot reference and TAKES
   the supplied reference; it does not retain the replacement. Neither API
   can be substituted by writes to a guessed pool/refcount layout. */
typedef void (__attribute__((sysv_abi))*g6cb_retain_fn)(void* arena,void* allocation);
typedef void (__attribute__((sysv_abi))*g6cb_replace_fn)(void* context,uint64_t index,void* allocation);
struct g6cb_native {
    g6cb_retain_fn retain;
    g6cb_replace_fn replace;
};
struct g6cb_scope {
    void* context;
    void* pointer;
    void* pool;
    struct g6cb_native native;
    uint16_t handle,length;
    uint8_t active,descriptor;
    uint8_t saved[G6CB_DESCRIPTOR_BYTES];
};

/* Scope storage must initially be zero. The caller owns this command context
   on the current render thread and has verified both callbacks/context/handle
   against the native build. No TLS or game globals are read here.
   private_cb is a separate, stable 480-byte CPU payload, valid through end.
   A successful begin must ALWAYS be paired with end after the original
   dispatch (including its original upload); nested scopes must end LIFO.
   Rejected begin changes neither the binding nor its ownership. */
int g6cb_begin(struct g6cb_scope*,void* context,uint16_t handle,
               const void* private_cb,const struct g6cb_native*);
/* A reviewed shader may read private fields appended after the original CB.
   Native upload ownership protects those fields until GPU consumption. */
int g6cb_begin_bytes(struct g6cb_scope*,void* context,uint16_t handle,
                    const void* private_cb,uint16_t bytes,const struct g6cb_native*);
/* Restores a raw or uploaded binding, transferring the retained reference
   back to the slot. Releases any private upload through the native delayed
   recycle path. Only this slot's descriptor/binding and dirty stage bit are
   changed: unrelated command state and dirty bits survive. */
int g6cb_end(struct g6cb_scope*);
#endif
