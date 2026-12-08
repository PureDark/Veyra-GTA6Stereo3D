#include "query_timing.h"
#include "query_memory.h"

enum { FREE, RESERVED, BEGUN, ENDED, SUBMITTED };
enum { COPY_GPU_CLOCK = 9, COPY_DST_TC = 5, RELEASE_DST_TC = 1,
       RELEASE_CLOCK = 3, RELEASE_VALUE64 = 2, RELEASE_WRITE_CONFIRM = 3,
       BOTTOM_OF_PIPE_TS = 0x28, EVENT_END_OF_PIPE = 5,
       RELEASE_BYPASS = 3, GCR_GL2_WRITEBACK = 1u << 9,
       GCR_GL2_INVALIDATE = 1u << 8, GCR_GL1_INVALIDATE = 1u << 3,
       GCR_GLV_INVALIDATE = 1u << 2, GCR_GLM_INVALIDATE = 1u << 1 };

int qt_init(struct qt_pool *p, struct qt_slot *slots, uint32_t count, uint64_t gpu,
            volatile const uint64_t *cpu, size_t bytes, int coherent) {
    if (!p || !slots || !count || !cpu || !gpu || coherent != 1 ||
        ((gpu | (uintptr_t)cpu) & (QT_STRIDE-1)) || bytes / QT_STRIDE < count ||
        gpu > UINT64_MAX - ((uint64_t)count*QT_STRIDE-1) ||
        (uintptr_t)cpu > UINTPTR_MAX - ((size_t)count*QT_STRIDE-1)) return QT_INVALID;
    memset(slots, 0, sizeof(*slots)*count);
    *p = (struct qt_pool){slots,cpu,gpu,0,count,0};
    return QT_OK;
}
int qt_reserve(struct qt_pool *p, uint64_t render, unsigned enabled, struct qt_handle *h) {
    if (!p || !h || !p->slots || !p->count || enabled > 1 || p->generation == UINT64_MAX)
        return QT_INVALID;
    for (uint32_t n=0; n<p->count; ++n) {
        uint32_t i=p->cursor;
        p->cursor=i+1==p->count ? 0 : i+1;
        if (p->slots[i].state != FREE) continue;
        p->slots[i]=(struct qt_slot){++p->generation,render,RESERVED,enabled};
        *h=(struct qt_handle){p->generation,i};
        return QT_OK;
    }
    return QT_NOT_READY;
}
static struct qt_slot *lookup(struct qt_pool *p, struct qt_handle h) {
    if (!p || !p->slots || h.slot>=p->count || h.generation==0 ||
        p->slots[h.slot].generation!=h.generation) return NULL;
    return &p->slots[h.slot];
}
int qt_begin(struct qt_pool *p, struct qt_handle h, uint32_t *out, size_t cap) {
    struct qt_slot *s=lookup(p,h);
    if (!s || s->state!=RESERVED || !out || cap<QT_BEGIN_WORDS) return QT_INVALID;
    const uint64_t address=p->gpu_base+(uint64_t)h.slot*QT_STRIDE;
    const uint32_t words[QT_BEGIN_WORDS]={
        0xc0044000, COPY_GPU_CLOCK | (COPY_DST_TC<<8) | (1u<<16) | (1u<<20),
        0,0,(uint32_t)address,(uint32_t)(address>>32)
    };
    memcpy(out,words,sizeof(words));
    s->state=BEGUN;
    return QT_OK;
}
int qt_end(struct qt_pool *p, struct qt_handle h, uint32_t *out, size_t cap) {
    struct qt_slot *s=lookup(p,h);
    if (!s || s->state!=BEGUN || !out || cap<QT_END_WORDS) return QT_INVALID;
    const uint64_t end=p->gpu_base+(uint64_t)h.slot*QT_STRIDE+8;
    const uint64_t ticket=end+8;
    const uint32_t event=BOTTOM_OF_PIPE_TS | (EVENT_END_OF_PIPE<<8) | (RELEASE_BYPASS<<25);
    /* A gfx10 RELEASE_MEM uses its own GCR layout in ordinal2[23:12].
     * Include query stores (and the earlier start timestamp) in a whole-L2
     * writeback before marking the end. Source: AMD PAL BuildReleaseMemInternal.
     * The same cache-control bits occur in the final native EOP capture. */
    const uint32_t flush=GCR_GL2_WRITEBACK | GCR_GL2_INVALIDATE | GCR_GL1_INVALIDATE |
                         GCR_GLV_INVALIDATE | GCR_GLM_INVALIDATE;
    const uint32_t dst=(RELEASE_DST_TC<<16) | (RELEASE_WRITE_CONFIRM<<24);
    const uint32_t words[QT_END_WORDS]={
        0xc0064900,event | (flush<<12),dst | ((uint32_t)RELEASE_CLOCK<<29),
        (uint32_t)end,(uint32_t)(end>>32),0,0,0,
        /* Couple CPU publication to its own GPU cache writeback. The start
         * and end markers are not a substitute for a shader-output release. */
        0xc0064900,event | ((uint32_t)GCR_GL2_WRITEBACK<<12),
        dst | ((uint32_t)RELEASE_VALUE64<<29),
        (uint32_t)ticket,(uint32_t)(ticket>>32),(uint32_t)h.generation,(uint32_t)(h.generation>>32),0
    };
    memcpy(out,words,sizeof(words));
    s->state=ENDED;
    return QT_OK;
}
int qt_cancel(struct qt_pool *p, struct qt_handle h) {
    struct qt_slot *s=lookup(p,h);
    if (!s || s->state<RESERVED || s->state>ENDED) return QT_INVALID;
    s->state=FREE;
    return QT_OK;
}
int qt_submitted(struct qt_pool *p, struct qt_handle h) {
    struct qt_slot *s=lookup(p,h);
    if (!s || s->state!=ENDED) return QT_INVALID;
    s->state=SUBMITTED;
    return QT_OK;
}
int qt_collect(struct qt_pool *p, struct qt_handle h, struct qt_sample *out) {
    struct qt_slot *s=lookup(p,h);
    if (!s || s->state!=SUBMITTED || !out) return QT_INVALID;
    volatile const uint64_t *record=p->mapped+(size_t)h.slot*(QT_STRIDE/sizeof(uint64_t));
    if (__atomic_load_n(record+2,__ATOMIC_ACQUIRE)!=h.generation) return QT_NOT_READY;
    uint64_t begin=record[0], end=record[1];
    s->state=FREE;
    if (end<begin) return QT_INVALID;
    *out=(struct qt_sample){s->render_id,begin,end,s->enabled};
    return QT_OK;
}
