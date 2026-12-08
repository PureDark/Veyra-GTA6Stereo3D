#include "lux_patch.h"

static int g6lx_same8(const uint8_t* a, const uint8_t* b)
{
    unsigned i;
    for (i = 0; i < 8; ++i)
        if (a[i] != b[i])
            return 0;
    return 1;
}

static uint32_t g6lx_fnv(const uint8_t* data, unsigned size)
{
    uint32_t hash = 2166136261u;
    unsigned i;
    for (i = 0; i < size; ++i)
        hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

static void g6lx_put32(uint8_t* where, uint32_t value)
{
    where[0] = (uint8_t)value;
    where[1] = (uint8_t)(value >> 8);
    where[2] = (uint8_t)(value >> 16);
    where[3] = (uint8_t)(value >> 24);
}

static int g6lx_branch(unsigned from, unsigned to, uint32_t* encoded)
{
    const int64_t delta = (int64_t)to - (int64_t)from - 4;
    const int64_t dwords = delta / 4;
    if (delta % 4 || dwords < -32768 || dwords > 32767)
        return 0;
    *encoded = 0xbf820000u | ((uint32_t)dwords & 65535u);
    return 1;
}

static int g6lx_sites_valid(const uint8_t* code,
                           const struct g6lx_patch* patch)
{
    unsigned i;
    if (!code || !patch || !patch->count ||
        patch->site_start > G6LX_SITE_COUNT ||
        patch->count > G6LX_SITE_COUNT - patch->site_start ||
        patch->restore_start > G6LX_RESTORE_COUNT ||
        patch->restore_count > G6LX_RESTORE_COUNT - patch->restore_start ||
        patch->native_bytes < 8 || (patch->native_bytes & 3))
        return 0;
    for (i = 0; i < patch->count; ++i) {
        const struct g6lx_site* site = &g6lx_sites[patch->site_start + i];
        if ((site->offset & 3) || site->offset > patch->native_bytes - 8 ||
            site->sgpr > 98 ||
            (i && site->offset < g6lx_sites[patch->site_start + i - 1].offset + 8) ||
            !g6lx_same8(code + site->offset, site->native))
            return 0;
    }
    for (i = 0; i < patch->restore_count; ++i) {
        const struct g6lx_restore* r = &g6lx_restores[patch->restore_start + i];
        unsigned j;
        if ((r->offset & 3) || r->offset > patch->native_bytes - 8 ||
            (r->load_offset & 3) || r->load_offset > patch->native_bytes - 8 ||
            !g6lx_same8(code + r->offset, r->native) ||
            !g6lx_same8(code + r->load_offset, r->load))
            return 0;
        for (j = 0; j < patch->count; ++j) {
            unsigned at = g6lx_sites[patch->site_start + j].offset;
            if (r->offset < at + 8 && at < r->offset + 8)
                return 0;
        }
    }
    return 1;
}

unsigned g6lx_suffix_bytes(const struct g6lx_patch* patch)
{
    if (!patch || !patch->count || patch->count > G6LX_SITE_COUNT ||
        patch->restore_count > G6LX_RESTORE_COUNT)
        return 0;
    return patch->count * 36u + patch->restore_count * 24u;
}

int g6lx_validate_native(const uint8_t* native, unsigned bytes,
                        const struct g6lx_patch* patch)
{
    return native && patch && bytes == patch->native_bytes &&
           g6lx_fnv(native, bytes) == patch->native_fnv32 &&
           g6lx_sites_valid(native, patch);
}

unsigned g6lx_patch_code(uint8_t* cloned, unsigned capacity,
                        const struct g6lx_patch* patch,
                        const uint32_t descriptor[4], unsigned suffix_offset)
{
    unsigned i, suffix_bytes, used;
    uint32_t value[4];
    if (!cloned || !patch || !descriptor || capacity < patch->native_bytes ||
        suffix_offset < patch->native_bytes || (suffix_offset & 3) ||
        patch->count > UINT32_MAX / 36u ||
        !g6lx_sites_valid(cloned, patch))
        return 0;
    suffix_bytes = g6lx_suffix_bytes(patch);
    if (!suffix_bytes)
        return 0;
    if (suffix_offset > capacity || suffix_bytes > capacity - suffix_offset)
        return 0;
    used = suffix_offset + suffix_bytes;
    /* Preflight every branch before any writes; reject without partial patch. */
    for (i = 0; i < patch->count; ++i) {
        uint32_t unused;
        const unsigned tail = suffix_offset + i * 36u;
        const struct g6lx_site* site = &g6lx_sites[patch->site_start + i];
        if (!g6lx_branch(site->offset, tail, &unused) ||
            !g6lx_branch(tail + 32u, site->offset + 8u, &unused))
            return 0;
    }
    for (i = 0; i < patch->restore_count; ++i) {
        uint32_t unused;
        const struct g6lx_restore* r = &g6lx_restores[patch->restore_start + i];
        const unsigned tail = suffix_offset + patch->count * 36u + i * 24u;
        if (!g6lx_branch(r->offset, tail, &unused) ||
            !g6lx_branch(tail + 20u, r->offset + 8u, &unused))
            return 0;
    }
    /* Allow descriptor to alias clone storage; snapshot before overwriting. */
    for (i = 0; i < 4; ++i)
        value[i] = descriptor[i];
    for (i = 0; i < patch->count; ++i) {
        uint32_t branch;
        unsigned j;
        const struct g6lx_site* site = &g6lx_sites[patch->site_start + i];
        const unsigned tail = suffix_offset + i * 36u;
        g6lx_branch(site->offset, tail, &branch);
        g6lx_put32(cloned + site->offset, branch);
        g6lx_put32(cloned + site->offset + 4u, 0xbf800000u); /* s_nop 0 */
        for (j = 0; j < 4; ++j) {
            /* Force literal source even for 0/1: fixed eight-byte instruction.
             * gfx1013 SOP1 s_mov_b32 does not modify SCC, VCC, EXEC or M0. */
            g6lx_put32(cloned + tail + j * 8u,
                       0xbe8003ffu | ((uint32_t)(site->sgpr + j) << 16));
            g6lx_put32(cloned + tail + j * 8u + 4u, value[j]);
        }
        g6lx_branch(tail + 32u, site->offset + 8u, &branch);
        g6lx_put32(cloned + tail + 32u, branch);
    }
    for (i = 0; i < patch->restore_count; ++i) {
        uint32_t branch;
        unsigned j;
        const struct g6lx_restore* r = &g6lx_restores[patch->restore_start + i];
        const unsigned tail = suffix_offset + patch->count * 36u + i * 24u;
        g6lx_branch(r->offset, tail, &branch);
        g6lx_put32(cloned + r->offset, branch);
        g6lx_put32(cloned + r->offset + 4u, 0xbf800000u);
        for (j = 0; j < 8; ++j) {
            cloned[tail + j] = r->load[j];
            cloned[tail + 12u + j] = r->native[j];
        }
        /* Drain the restored native descriptor before replaying its scalar
         * read. Existing later waitcnt still protects the scalar consumer. */
        g6lx_put32(cloned + tail + 8u, 0xbf8cc07fu); /* lgkmcnt(0) */
        g6lx_branch(tail + 20u, r->offset + 8u, &branch);
        g6lx_put32(cloned + tail + 20u, branch);
    }
    return used;
}
