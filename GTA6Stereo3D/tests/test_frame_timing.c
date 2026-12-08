#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "camera_protocol.h"

static int game=1;
static FILE* timing_log;
#define logf timing_log
#include "../mod/pro_rt_timing.h"
#undef logf

static void sample(uint64_t session,uint64_t frame,uint64_t timestamp){
    uint32_t tag[32]={0};
    tag[1]=0x308;
    g6a_put64(tag+4,frame);
    g6a_put64(tag+6,timestamp);
    pro_rt_timing(session,tag);
}

int main(void){
    timing_log=tmpfile();
    assert(timing_log);
    uint64_t frame=1,time=10000;
    sample(1,frame,time);
    for(unsigned i=0;i<300;++i){
        ++frame;time+=(i<295?33000:45000);sample(1,frame,time);
    }
    frame+=3;time+=99000;sample(1,frame,time);
    for(unsigned i=0;i<300;++i){
        ++frame;time+=33000;sample(1,frame,time);
    }
    assert(pro_window.count==0);
    rewind(timing_log);
    char row[512];
    assert(fgets(row,sizeof(row),timing_log)&&strstr(row,"missing=0 p95_us=33000 p99_us=45000 max_us=45000 over40ms=5"));
    assert(fgets(row,sizeof(row),timing_log)&&strstr(row,"native_fps=30.30")&&strstr(row,"missing=2 p95_us=33000"));
    sample(2,1,1000);
    assert(pro_window.session==2&&pro_window.count==0&&pro_window.missing==0);
    fclose(timing_log);
    puts("PASS native cadence: independent sessions, consecutive stamps, gaps and percentiles");
}
