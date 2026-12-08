#include "aim.h"

G6W_DATA struct g6w_control_block g6w_control = {1, 0, UINT64_C(189752200)};
G6W_DATA struct g6w_status_block g6w_status = {1, sizeof(struct g6w_status_block), 0, {0}};
G6W_DATA uint64_t g6w_resume = UINT64_C(141009033);

static inline __attribute__((always_inline)) uint64_t rd64(uint64_t p) {
    uint64_t v; __builtin_memcpy(&v, (const void *)(uintptr_t)p, 8); return v;
}
static inline __attribute__((always_inline)) uint32_t rd32(uint64_t p) {
    uint32_t v; __builtin_memcpy(&v, (const void *)(uintptr_t)p, 4); return v;
}
static inline __attribute__((always_inline)) uint8_t rd8(uint64_t p) { return *(const uint8_t *)(uintptr_t)p; }
static inline __attribute__((always_inline)) int finite32(float v) {
    union {float f; uint32_t u;} b; b.f = v;
    return (b.u & UINT32_C(2139095040)) != UINT32_C(2139095040);
}
static inline __attribute__((always_inline)) int same16(const void *a, const void *b) {
    const uint8_t *x = a, *y = b;
    for (unsigned i = 0; i != 16; ++i) if (x[i] != y[i]) return 0;
    return 1;
}

G6W_CODE enum g6w_reason G6W_ABI
g6w_rewrite(struct g6w_frame *f, const float axis[3], uint64_t generation) {
    float o[4], old[4], target[4], difference[4];
    double d[3], axis2 = 0.0, length2 = 0.0;
    if (!f || !axis || !f->rsi || !generation) return G6W_IDENTITY;
    uint8_t *desc = (uint8_t *)(uintptr_t)f->rsi;
    if (!same16(f->ymm[6], desc + 272) || !same16(f->ymm[0], desc + 336))
        return G6W_SITE_STATE;
    __builtin_memcpy(o, f->ymm[6], 16);
    __builtin_memcpy(old, f->ymm[0], 16);
    for (unsigned i = 0; i != 4; ++i)
        if (!finite32(o[i]) || !finite32(old[i])) return G6W_NUMBER;
    for (unsigned i = 0; i != 3; ++i) {
        if (!finite32(axis[i])) return G6W_NUMBER;
        d[i] = (double)old[i] - (double)o[i];
        length2 += d[i] * d[i];
        axis2 += (double)axis[i] * (double)axis[i];
    }
    /* Keep the native rsqrt / basis computations away from zero and overflow. */
    if (!(length2 > 0.0000000001 && length2 < 1.0e30) || !(axis2 > 1.0e-12))
        return G6W_NUMBER;
    double axis_inv = 1.0 / __builtin_sqrt(axis2);
    for (unsigned i = 0; i != 3; ++i) d[i] = axis[i] * axis_inv;
    /* Native cache basis crosses world Y; later spread basis uses XY projection. */
    if (d[0]*d[0] + d[2]*d[2] <= 1.0e-8 || d[0]*d[0] + d[1]*d[1] <= 1.0e-8)
        return G6W_AXIS_POLE;
    double length = __builtin_sqrt(length2), new_length2 = 0.0;
    for (unsigned i = 0; i != 3; ++i) {
        target[i] = (float)((double)o[i] + d[i] * length);
        difference[i] = target[i] - o[i];
        if (!finite32(target[i]) || !finite32(difference[i])) return G6W_NUMBER;
        new_length2 += (double)difference[i] * difference[i];
    }
    target[3] = old[3];
    difference[3] = target[3] - o[3];
    if (!finite32(difference[3]) || !(new_length2 > 0.0000000001) ||
        new_length2 < length2 * 0.9999 || new_length2 > length2 * 1.0001)
        return G6W_NUMBER;
    /* No writes above this point. Preserve all origin and non-target bytes. */
    __builtin_memcpy(desc + 288, target, 16);
    __builtin_memcpy(desc + 320, target, 16);
    __builtin_memcpy(desc + 336, target, 16);
    __builtin_memcpy(f->ymm[0], target, 16);
    __builtin_memcpy(f->ymm[3], difference, 16);
    return G6W_SUCCESS;
}

static G6W_CODE enum g6w_reason G6W_ABI check_site(struct g6w_frame *f) {
    if (!f || !f->r14 || !f->rsi || !f->r10 || (f->entry_rsp & 15) ||
        f->rbp != f->entry_rsp + 2624 || f->r8 != f->rsi + 336)
        return G6W_SITE_STATE;
    if (rd64(f->rbp - 2384) != f->rsi || rd64(f->rbp - 2288) != f->r14 ||
        rd64(f->rsi + 80) != f->r10 || !rd64(f->r14 + 832))
        return G6W_SITE_STATE;
    if (rd8(f->rsi + 436) != 0 || (f->r12 & 255) != 0 || (f->rdx & 255) == 0)
        return G6W_BRANCH;
    uint32_t index = rd32(f->r10 + 156) & UINT32_C(131071);
    uint64_t global = __atomic_load_n(&g6w_control.registry_global, __ATOMIC_RELAXED);
    if (index == 131071 || !global) return G6W_REGISTRY;
    uint64_t registry = rd64(global);
    if (!registry || !(rd8(registry + index) & 2)) return G6W_REGISTRY;
    return G6W_SUCCESS;
}

G6W_CODE void G6W_ABI g6w_on_entry(struct g6w_frame *f) {
    enum g6w_reason why;
    __atomic_fetch_add(&g6w_status.total, 1, __ATOMIC_RELAXED);
    if (!__atomic_load_n(&g6w_control.enabled, __ATOMIC_RELAXED)) {
        why = G6W_DISABLED;
    } else if ((why = check_site(f)) == G6W_SUCCESS) {
        float axis[3]; uint64_t generation = 0;
        if (g6v_weapon_axis(f->r14, f->r10, axis, &generation) != 1 || !generation)
            why = G6W_IDENTITY;
        else
            why = g6w_rewrite(f, axis, generation);
    }
    __atomic_fetch_add(&g6w_status.reasons[why], 1, __ATOMIC_RELAXED);
}
