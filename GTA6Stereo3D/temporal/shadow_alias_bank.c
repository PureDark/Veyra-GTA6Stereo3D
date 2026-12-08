#include "shadow_alias_bank.h"
#ifdef G6_HISTORY_NATIVE
#include <stddef.h>
void* memset(void*,int,size_t);
static int memcmp(const void* a,const void* b,size_t n){
    const unsigned char* x=a;const unsigned char* y=b;
    while(n--){if(*x!=*y)return *x<*y?-1:1;++x;++y;}return 0;
}
#else
#include <string.h>
#endif

const uint16_t g6sh_alias_offsets[G6SH_ALIAS_COUNT] = {
    0x248, 0x250, 0x258, 0x260, 0x2c8, 0x2d0, 0x2b8, 0x2c0,
    0x350, 0x358, 0x360, 0x368, 0x2e8, 0x2f0
};

static unsigned alias_group(unsigned index) {
    return index < 12 ? index / 4 : G6SH_PREV_DEPTH;
}

static int aliases_equal(const struct g6sh_aliases *a,
                         const struct g6sh_aliases *b) {
    return memcmp(a->value, b->value, sizeof(a->value)) == 0;
}

static int contains(const struct g6sh_aliases *a, uint64_t value) {
    unsigned i;
    for (i = 0; i < G6SH_ALIAS_COUNT; ++i)
        if (value && a->value[i] == value) return 1;
    return 0;
}

static int layout_valid(const struct g6sh_layout *l) {
    static const uint8_t formats[G6SH_GROUP_COUNT] = {0x39, 0x3e, 0x3d, 0x36};
    unsigned i;
    if (l->version != G6SH_LAYOUT_VERSION || !l->singleton || !l->mode ||
        (l->enabled_groups & ~15u) || (l->enabled_groups & 9u) != 9u)
        return 0;
    for (i = 0; i < G6SH_GROUP_COUNT; ++i) {
        if (l->enabled_groups & (1u << i)) {
            if (!l->width[i] || !l->height[i] || l->format[i] != formats[i])
                return 0;
        } else if (l->width[i] || l->height[i] || l->format[i]) return 0;
    }
    return 1;
}

/* Do not compare padding bytes in the host-supplied layout. */
static int layout_equal(const struct g6sh_layout *a, const struct g6sh_layout *b) {
    return a->version == b->version && a->enabled_groups == b->enabled_groups &&
           a->singleton == b->singleton && a->resource_epoch == b->resource_epoch &&
           a->mode == b->mode && !memcmp(a->width, b->width, sizeof(a->width)) &&
           !memcmp(a->height, b->height, sizeof(a->height)) &&
           !memcmp(a->format, b->format, sizeof(a->format));
}

static int resources_valid(const struct g6sh_aliases *a,
                           const struct g6sh_layout *layout) {
    unsigned i, j;
    for (i = 0; i < G6SH_ALIAS_COUNT; ++i) {
        unsigned required = (layout->enabled_groups >> alias_group(i)) & 1u;
        if (!!a->value[i] != required) return 0;
        for (j = 0; j < i; ++j)
            if (a->value[i] && a->value[i] == a->value[j]) return 0;
    }
    return 1;
}

static int resources_disjoint(const struct g6sh_aliases *a,
                              const struct g6sh_aliases *b) {
    unsigned i;
    for (i = 0; i < G6SH_ALIAS_COUNT; ++i)
        if (contains(b, a->value[i])) return 0;
    return 1;
}

/* Failed creation may report a partial bank. Never send a native/accepted
   other-eye handle to the destroy callback, even for an invalid callback result. */
static void discard_candidate(const struct g6sh_callbacks *cb, unsigned eye,
                              const struct g6sh_aliases *original,
                              const struct g6sh_aliases *other,
                              struct g6sh_aliases *candidate) {
    struct g6sh_aliases owned = {{0}};
    unsigned i;
    int any = 0;
    for (i = 0; i < G6SH_ALIAS_COUNT; ++i) {
        uint64_t h = candidate->value[i];
        if (!h || contains(original, h) || (other && contains(other, h)) ||
            contains(&owned, h)) continue;
        owned.value[i] = h;
        any = 1;
    }
    if (any) cb->destroy(cb->context, eye, &owned);
    memset(candidate, 0, sizeof(*candidate));
}

static void invalidate_eye(struct g6sh_bank *b, unsigned eye, int restart) {
    struct g6sh_eye *e = &b->eye[eye];
    e->valid = 0;
    e->lod_valid = 0;
    e->epoch = b->epoch;
    if (restart) {
        e->generation = 0;
        e->phase = 0;
        e->last_frame = 0;
    }
}

static int bump_epoch(struct g6sh_bank *b) {
    if (b->epoch == UINT64_MAX) {
        b->faulted = 1;
        b->eye[0].valid = b->eye[1].valid = 0;
        b->eye[0].lod_valid = b->eye[1].lod_valid = 0;
        return G6SH_COUNTER_EXHAUSTED;
    }
    ++b->epoch;
    return G6SH_OK;
}

static void fault(struct g6sh_bank *b) {
    b->faulted = 1;
    (void)bump_epoch(b);
    invalidate_eye(b, 0, 0);
    invalidate_eye(b, 1, 0);
}

void g6sh_bank_init(struct g6sh_bank *b) {
    if (b) memset(b, 0, sizeof(*b));
}

int g6sh_bank_create(struct g6sh_bank *b, const struct g6sh_layout *layout,
                    const struct g6sh_aliases *original,
                    const struct g6sh_callbacks *cb) {
    struct g6sh_aliases staged[2] = {{{0}}, {{0}}};
    unsigned eye;
    if (!b || !layout || !original || !cb || !cb->create || !cb->destroy)
        return G6SH_INVALID_ARGUMENT;
    if (b->ready || b->active) return G6SH_BUSY;
    if (!layout_valid(layout) || !resources_valid(original, layout))
        return G6SH_INVALID_LAYOUT;
    if (b->epoch == UINT64_MAX) return G6SH_COUNTER_EXHAUSTED;
    for (eye = 0; eye < 2; ++eye) {
        int created = cb->create(cb->context, eye, layout, original, &staged[eye]);
        if (!created || !resources_valid(&staged[eye], layout) ||
            !resources_disjoint(&staged[eye], original) ||
            (eye && !resources_disjoint(&staged[eye], &staged[0]))) {
            discard_candidate(cb, eye, original, eye ? &staged[0] : 0, &staged[eye]);
            if (eye) discard_candidate(cb, 0, original, 0, &staged[0]);
            return G6SH_RESOURCE_FAILURE;
        }
    }
    b->layout = *layout;
    b->original = *original;
    b->callbacks = *cb;
    ++b->epoch;
    for (eye = 0; eye < 2; ++eye) {
        memset(&b->eye[eye], 0, sizeof(b->eye[eye]));
        b->eye[eye].resource = staged[eye];
        b->eye[eye].epoch = b->epoch;
    }
    b->faulted = 0;
    b->ready = 1;
    return G6SH_OK;
}

static void map_aliases(const struct g6sh_aliases *source, unsigned physical,
                        unsigned native, struct g6sh_aliases *dest) {
    unsigned group, pair;
    for (group = 0; group < 3; ++group) {
        unsigned base = group * 4;
        for (pair = 0; pair < 2; ++pair) {
            unsigned to = base + pair * 2;
            dest->value[to + native] = source->value[to + physical];
            dest->value[to + (1u - native)] = source->value[to + (1u - physical)];
        }
    }
    dest->value[12] = source->value[12];
    dest->value[13] = source->value[13];
}

int g6sh_bank_begin(struct g6sh_bank *b, const struct g6sh_layout *layout,
                   unsigned eye, unsigned native_slot, uint64_t frame,
                   struct g6sh_aliases *aliases, struct g6sh_ticket *ticket) {
    struct g6sh_eye *e;
    struct g6sh_ticket t;
    if (!b || !layout || !aliases || !ticket || eye > 1 || native_slot > 1 || !frame)
        return G6SH_INVALID_ARGUMENT;
    if (b->active) return G6SH_BUSY;
    if (!b->ready || b->faulted) return G6SH_NOT_READY;
    if (!layout_equal(layout, &b->layout)) { fault(b); return G6SH_INVALID_LAYOUT; }
    if (!aliases_equal(aliases, &b->original)) { fault(b); return G6SH_ALIAS_CHANGED; }
    e = &b->eye[eye];
    if (frame <= e->last_frame) return G6SH_STALE_FRAME;
    if (b->serial == UINT64_MAX || e->generation == UINT64_MAX)
        return G6SH_COUNTER_EXHAUSTED;
    memset(&t, 0, sizeof(t));
    t.serial = ++b->serial;
    t.epoch = e->epoch;
    t.generation = e->generation;
    t.frame = frame;
    t.phase = e->phase;
    t.eye = (uint8_t)eye;
    t.native_slot = (uint8_t)native_slot;
    t.current_slot = (uint8_t)(e->generation & 1u);
    t.valid = e->valid;
    t.lod_valid = e->lod_valid;
    map_aliases(&e->resource, t.current_slot, native_slot, &b->active_aliases);
    b->active_ticket = t;
    b->active = 1;
    *aliases = b->active_aliases;
    *ticket = t;
    return G6SH_OK;
}

static int ticket_equal(const struct g6sh_ticket *a, const struct g6sh_ticket *b) {
    return a->serial == b->serial && a->epoch == b->epoch &&
           a->generation == b->generation && a->frame == b->frame &&
           a->phase == b->phase && a->eye == b->eye &&
           a->native_slot == b->native_slot && a->current_slot == b->current_slot &&
           a->valid == b->valid && a->lod_valid == b->lod_valid;
}

int g6sh_bank_finish(struct g6sh_bank *b, const struct g6sh_layout *layout,
                    const struct g6sh_ticket *ticket, int complete,
                    int lod_valid, struct g6sh_aliases *aliases) {
    struct g6sh_eye *e;
    int result = G6SH_OK;
    if (!b || !layout || !ticket || !aliases) return G6SH_INVALID_ARGUMENT;
    if (!b->active || !ticket_equal(ticket, &b->active_ticket))
        return G6SH_STALE_TICKET;
    if (!layout_equal(layout, &b->layout)) { fault(b); return G6SH_INVALID_LAYOUT; }
    if (!aliases_equal(aliases, &b->active_aliases)) { fault(b); return G6SH_ALIAS_CHANGED; }
    e = &b->eye[ticket->eye];
    *aliases = b->original;
    b->active = 0;
    if (complete && !b->faulted) {
        ++e->generation;
        ++e->phase; /* Native unsigned frame counter wrap is intentional. */
        e->last_frame = ticket->frame;
        e->valid = 1;
        e->lod_valid = (uint8_t)(!!lod_valid && !!(b->layout.enabled_groups & 4u));
    } else {
        result = bump_epoch(b);
        invalidate_eye(b, ticket->eye, 0);
    }
    memset(&b->active_ticket, 0, sizeof(b->active_ticket));
    memset(&b->active_aliases, 0, sizeof(b->active_aliases));
    return result;
}

int g6sh_bank_restore(struct g6sh_bank *b, const struct g6sh_layout *layout,
                     struct g6sh_aliases *aliases) {
    if (!b || !layout || !aliases) return G6SH_INVALID_ARGUMENT;
    if (!b->ready) return G6SH_NOT_READY;
    if (b->active) {
        struct g6sh_ticket ticket = b->active_ticket;
        return g6sh_bank_finish(b, layout, &ticket, 0, 0, aliases);
    }
    if (!layout_equal(layout, &b->layout)) { fault(b); return G6SH_INVALID_LAYOUT; }
    if (!aliases_equal(aliases, &b->original)) { fault(b); return G6SH_ALIAS_CHANGED; }
    return G6SH_OK;
}

int g6sh_bank_reset(struct g6sh_bank *b, unsigned eye_mask) {
    unsigned eye;
    int result;
    if (!b || !eye_mask || (eye_mask & ~3u)) return G6SH_INVALID_ARGUMENT;
    if (b->active) return G6SH_BUSY;
    if (!b->ready || b->faulted) return G6SH_NOT_READY;
    result = bump_epoch(b);
    if (result != G6SH_OK) return result;
    for (eye = 0; eye < 2; ++eye)
        if (eye_mask & (1u << eye)) invalidate_eye(b, eye, 1);
    return G6SH_OK;
}

int g6sh_bank_destroy(struct g6sh_bank *b) {
    unsigned eye;
    if (!b) return G6SH_INVALID_ARGUMENT;
    if (b->active) return G6SH_BUSY;
    if (!b->ready) return G6SH_OK;
    for (eye = 0; eye < 2; ++eye) {
        b->callbacks.destroy(b->callbacks.context, eye, &b->eye[eye].resource);
        memset(&b->eye[eye], 0, sizeof(b->eye[eye]));
    }
    memset(&b->original, 0, sizeof(b->original));
    memset(&b->layout, 0, sizeof(b->layout));
    memset(&b->callbacks, 0, sizeof(b->callbacks));
    b->ready = 0;
    b->faulted = 0;
    /* Keep serial/epoch across re-create, so old tickets cannot match again. */
    return G6SH_OK;
}
