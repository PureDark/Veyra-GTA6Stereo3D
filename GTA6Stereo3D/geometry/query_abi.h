#pragma once
#include <stdint.h>
#include <stddef.h>
enum {G6BQ_MISS=0,G6BQ_HIT=1,G6BQ_UNSUPPORTED=2,G6BQ_OVERFLOW=3,
      G6BQ_BAD_INPUT=4,G6BQ_BOUNDS=5,G6BQ_FILTER_MISSING=6,G6BQ_STEP_LIMIT=7};
enum {G6BQ_STACK_WORDS=128,G6BQ_MAX_RAYS=256,G6BQ_MAX_STEPS=65536};
struct g6bq_ray {
    float origin[3],tmin,direction[3],tmax;
    uint32_t pixel,eye;uint64_t tag;
};
struct g6bq_hit {
    uint32_t status,steps,instance_index,physical_node;
    uint32_t metadata,geometry,rejected,reserved;
    uint64_t instance,blas,tag,frame;
    float t,numerator,denominator,bary_i,bary_j;
    uint32_t leaf[16];
    float world_to_local[12],local_to_world[12];
    uint32_t padding[3];
};
struct g6bq_root {
    uint64_t scene,rays,hits,stacks,filter,filter_bytes;
    uint32_t ray_count,max_steps;uint64_t frame;
};
_Static_assert(sizeof(struct g6bq_root)==64,"GPU kernel arguments");
_Static_assert(sizeof(struct g6bq_ray)==48,"GPU ray stride");
_Static_assert(sizeof(struct g6bq_hit)==256,"GPU hit stride");
_Static_assert(offsetof(struct g6bq_hit,leaf)==84,"GPU leaf offset");
_Static_assert(offsetof(struct g6bq_hit,world_to_local)==148,"GPU matrix offset");
