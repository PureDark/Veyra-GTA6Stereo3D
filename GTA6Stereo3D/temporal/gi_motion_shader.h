#ifndef G6_GI_MOTION_SHADER_H
#define G6_GI_MOTION_SHADER_H
#include <stddef.h>
#include <stdint.h>
/* Append to this dispatch's native-uploaded camera CB, at byte 0x1e0.
   Total private CB size=608. Never overwrite this upload while queued. */
struct g6g_motion_parameters {
    uint64_t previous_snapshot;
    float previous_motion_uv_scale[2];
    uint32_t valid;
    float depth_absolute_tolerance,depth_relative_tolerance;
    uint32_t reserved0;
    float current_clip_to_previous_z[4];
    float current_clip_to_previous_w[4];
    uint32_t width,height,pitch,reserved1;
    float current_lens_uv_bias[2];
    float previous_lens_uv_bias[2];
    uint32_t reserved2[8];
};
_Static_assert(sizeof(struct g6g_motion_parameters)==128,"GI parameter bytes");
_Static_assert(offsetof(struct g6g_motion_parameters,current_clip_to_previous_z)==32,"GI clip Z");
_Static_assert(offsetof(struct g6g_motion_parameters,width)==64,"GI dimensions");
_Static_assert(offsetof(struct g6g_motion_parameters,current_lens_uv_bias)==80,"GI lens bias");
/* All of these are host contracts, not inferred by the shader:
   - valid=1 only for source N, immutable N-1 snapshot, and N-2 eye history.
   - snapshot is 1920x1080, 1920 texel pitch, 8 bytes/texel: E8M16 + half2 MV.
   - Previous scale is hash314B8C17 buffer +4C/+50 from snapshot's source N-1.
   - Z/W rows map current clip (2u-1,1-2v,deviceDepth,1) to actual N-1
     clip, including origin rebase. They are NOT the GI N-2 previous VP.
   - Lens biases describe N->N-1 and N-1->N-2 respectively, in normalized UV.
   - Native queue ordering must make snapshot writes visible; pin snapshot
     storage until this dispatch has consumed it. CB upload lifetime alone
     does not protect a reused snapshot allocation.
   - depth tolerances are finite/nonnegative in device-depth units.
   Shader rejects unsupported dimensions, bad depth/MV and disocclusion per
   pixel. A rejected pixel uses UV=(2,2), invoking native history rejection.
   Shader table COMPUTE_PGM_RSRC1 low6 must allocate >=96 Wave32 VGPRs
   (encoding11); original SGPR/LDS/scratch/workgroup configuration stays.
*/
#endif
