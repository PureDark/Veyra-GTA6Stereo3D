#pragma once
#include "camera_protocol.h"
struct g6a_eye_camera {float view[16],projection[16],inverse[16];};
struct g6a_camera_state {
    struct g6a_control command;
    uint64_t received,client,sequence,sensor_received,sensor_frame,sensor_time,viewport,frame;
    uint64_t applied,previous_eye[2],previous_render,head_frame;
    uint32_t history,settings,eye,status,owned,active,recenter;
    float center[3],head[3];
    uint32_t sensor_age;
    struct g6a_eye_camera base,eyes[2];
    float original_lens[2],original_fov,original_alt_fov,original_alt_lens[2];
    float applied_view[16],applied_inverse[16],applied_lens[2],applied_fov;
};
enum g6a_status { G6A_CAMERA_OFF=0,G6A_CAMERA_ACTIVE=1,G6A_CAMERA_STALE=2,G6A_CAMERA_UNSUPPORTED=3,G6A_CAMERA_MISMATCH=4 };
int g6a_accept(struct g6a_camera_state*,const struct g6a_control_mailbox*,uint64_t session,uint64_t now);
int g6a_solve(struct g6a_camera_state*,const float view[16],const float projection[16],const float inverse[16],uint64_t frame,uint64_t now);
void g6a_camera_metadata(struct g6a_camera_state*,uint32_t camera[256],uint64_t viewport);
