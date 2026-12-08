#pragma once
#include "history_context.h"
#include "history_resource_hooks.h"
#include "history_motion.h"
struct g6hn_snapshot {
    struct g6hc_camera camera;
    uint64_t address,generation;
    float motion_scale[2],lens[2];
    uint32_t slot,valid,producer_ticket;
};
enum { G6HN_GI_READER=0, G6HN_SR_READER=1, G6HN_TAA_READER=2, G6HN_READERS=3 };
struct g6hn_read_scope { uint32_t slot,consumer,active; };
struct g6hn_state {
    uint64_t magic;
    uint32_t initialized,lock;
    struct g6sr_context sr;
    struct g6g_state gi;
    struct g6g_map gi_map;
    struct g6g_api gi_api;
    struct g6r_hooks hooks;
    struct g6hs_context context;
    struct g6hm_state motion;
    struct g6hn_snapshot snapshot,previous_snapshot;
    uint64_t gi_cb_generation;
    unsigned char gi_cb[544];
    uint32_t quarantined;
    /* pinned bits: 1 frozen, 2 GI claimed, 4 SR claimed, 8 postfx claimed. Pins expire only
       at the next joined graph; blocked slots remain excluded. */
    uint32_t sync_ticket,producer[2],reader[2][G6HN_READERS],blocked[2],pinned[2],sync_failed;
    float scale[2];
    uint32_t scale_valid,gi_dispatches,gi_private,gi_rejected,sr_submits,gi_warm,gi_cold;
    uint64_t allocations_ready,taa_snapshots,seed_calls;
};
void g6n_hist_context(const struct g6x_record*);
void g6n_hist_event(unsigned);
void g6n_hist_taa(uint64_t generation,unsigned slot,const uint32_t camera[256]);
void g6n_hist_motion_metadata(uint32_t camera[256],uint64_t generation);
int g6n_hist_before_taa(unsigned slot);
unsigned g6n_hist_available_mask(void);
/* Cold=0, warm=1, recording failure=-1. Each consumer has a separate fence;
   the frozen snapshot remains pinned until all graph recorders have joined. */
int g6n_hist_motion_begin(void* context,unsigned consumer,struct g6hm_parameters*,struct g6hn_read_scope*);
void g6n_hist_motion_end(void* context,struct g6hn_read_scope*);
