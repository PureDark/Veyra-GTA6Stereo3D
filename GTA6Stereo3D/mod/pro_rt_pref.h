#pragma once
#include <errno.h>
#include <stdio.h>
#include "../temporal/camera_protocol.h"

#ifndef G6_PRO_RT_PREF_PATH
#define G6_PRO_RT_PREF_PATH "/data/gta6-render-debug/pro-rt.txt"
#endif

static uint32_t pro_rt_desired=1,pro_rt_active=2;
static int pro_rt_pref_known;
static struct {
    uint64_t command;
    uint32_t enabled,status;
} pro_rt_last;

static void pro_rt_pref_load(void){
    pro_rt_desired=1;
    FILE* file=fopen(G6_PRO_RT_PREF_PATH,"rb");
    if(!file){pro_rt_pref_known=(errno==ENOENT);return;}
    int value=fgetc(file),tail=fgetc(file);
    if(tail=='\r')tail=fgetc(file);
    if(tail=='\n')tail=fgetc(file);
    pro_rt_pref_known=(value=='0'||value=='1')&&tail==EOF&&!ferror(file);
    fclose(file);
    if(pro_rt_pref_known)pro_rt_desired=(uint32_t)(value-'0');
}

static int pro_rt_pref_store(uint32_t value){
    const char* temp=G6_PRO_RT_PREF_PATH ".tmp";
    FILE* file=fopen(temp,"wb");
    if(!file)return 0;
    char data[2]={(char)('0'+value),'\n'};
    int ok=fwrite(data,1,sizeof(data),file)==sizeof(data) && fflush(file)==0;
    if(fclose(file)!=0)ok=0;
    if(ok&&rename(temp,G6_PRO_RT_PREF_PATH)==0)return 1;
    remove(temp);return 0;
}

/* The endpoint and its lease have already been checked by the UDP receiver.
 * Repeat the last ACK on retransmit, even across a game launch or exit. */
static int pro_rt_pref_receive(const struct g6a_pro_rt_request* q,uint64_t client,uint64_t sequence){
    if(!client||q->client!=client||!q->command||q->command!=sequence||q->enabled>1||q->reserved)return 0;
    if(q->command<pro_rt_last.command)return 0;
    if(q->command==pro_rt_last.command)return q->enabled==pro_rt_last.enabled;
    pro_rt_last.command=q->command;
    pro_rt_last.enabled=q->enabled;
    pro_rt_last.status=0;
    if(!pro_rt_pref_known||q->enabled!=pro_rt_desired){
        if(pro_rt_pref_store(q->enabled)){pro_rt_desired=q->enabled;pro_rt_pref_known=1;}
        else pro_rt_last.status=1;
    }
    return 1;
}
