#pragma once
#include <stdint.h>
#define G6V_MAX_BONES 1200
#define G6V_CHAIN 11
typedef struct { float x,y,z; } g6v_vec;
typedef struct { float x,y,z,w; } g6v_quat;
typedef struct { g6v_quat q; float t[4],s[4]; } g6v_qts;
typedef struct { g6v_vec p; g6v_quat q; } g6v_target;
struct g6v_rig { int spine[G6V_CHAIN],head,arm[2][4]; };
struct g6v_pose {
    unsigned count;
    const int16_t* parent;
    g6v_qts* local;
    g6v_qts* accum;
    unsigned char* changed;
    /* Immutable local bind QTS from each 80-byte skeleton bone record. */
    const g6v_qts* const* rest;
};
/* A fresh native animation pose is supplied each call. Work on a private copy;
 * changed bits: 1 accumulated QTS, 2 local rotation, 4 local translation xyz.
 * Head/wrists are hard targets; arms start from bind pose, including twist
 * helpers. Unreachable arms extend both segments to preserve grip.
 * The caller commits only after rechecking camera ownership and input age. */
int g6v_solve(struct g6v_pose*,const struct g6v_rig*,const g6v_target targets[3]);

enum g6v_reason { G6V_OFF=0,G6V_FIRST_PERSON=1,G6V_OTHER_CAMERA=2,G6V_BLENDING=3,
    G6V_NO_PLAYER=4,G6V_STALE_INPUT=5,G6V_INVALID_RIG=6,G6V_RECALIBRATING=7 };
struct g6v_view {
    uint64_t player,schema,gameplay_director,selected_director,previous_director;
    uint64_t gameplay_camera,selected_camera,previous_camera,camera_vtable;
    unsigned mode,exclusive_gameplay;
};
unsigned g6v_view_reason(const struct g6v_view*);
struct g6v_gate { uint64_t player,schema,camera,sequence;unsigned active,epoch; };
/* Loss of eligibility invalidates calibration immediately. Re-entry consumes
 * one fresh pose for calibration, so the previous session cannot be replayed. */
unsigned g6v_gate_step(struct g6v_gate*,const struct g6v_view*,uint64_t sequence,int fresh);
