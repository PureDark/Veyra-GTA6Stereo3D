#ifndef G6LX_PATCH_H
#define G6LX_PATCH_H
#include "lux_patch_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Check the untouched captured native program before any other clone patches.
 * Exact native size + FNV + individual load bytes; SHA256 is in manifest.json.
 * FNV is an identity guard, not a cryptographic authenticity check. */
int g6lx_validate_native(const uint8_t* native, unsigned bytes,
                        const struct g6lx_patch* patch);

/* Includes both same-eye descriptor tails and explicit native restore tails. */
unsigned g6lx_suffix_bytes(const struct g6lx_patch* patch);

/* Offline candidate, not integrated. Caller must already validate native and
 * choose its matching patch record. The clone may contain earlier MV patches.
 * suffix_offset is aligned, >= native_bytes, and AFTER all caller-owned suffixes.
 * Caller guarantees [suffix_offset, result) is available unused code storage.
 * Returns new used byte count, or zero without modifying clone on rejection.
 * Descriptor is embedded verbatim: referenced GPU allocation/lifetime/barriers
 * remain caller responsibilities. Do not patch live/in-flight executable code. */
unsigned g6lx_patch_code(uint8_t* cloned, unsigned capacity,
                        const struct g6lx_patch* patch,
                        const uint32_t descriptor[4], unsigned suffix_offset);

#ifdef __cplusplus
}
#endif
#endif
