/* Source-frame timestamps from the existing Stereo transport, before retries.
 * The samples measure game submission cadence, not GPU execution duration. */
struct pro_rt_window {
    uint64_t session,first,first_frame,previous,frame,missing;
    uint64_t intervals[300];
    unsigned count,late,kind;
};
static struct pro_rt_window pro_window;
static int pro_rt_compare(const void* a,const void* b){
    uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b;
    return (x>y)-(x<y);
}
static void pro_rt_timing(uint64_t session,const uint32_t* tag){
    struct pro_rt_window* w=&pro_window;
    uint64_t frame=g6a_u64(tag+4),stamp=g6a_u64(tag+6);
    if(!stamp||!frame)return;
    if(w->session!=session||w->kind!=tag[1]||stamp<=w->previous||frame<=w->frame){
        memset(w,0,sizeof(*w));w->kind=tag[1];w->session=session;
    }
    if(!w->previous){w->first=stamp;w->first_frame=frame;}
    else {
        uint64_t gap=frame-w->frame,delta=stamp-w->previous;
        w->missing+=gap-1;
        if(gap==1){
            w->intervals[w->count++]=delta;
            if(delta>40000)++w->late;
        }
    }
    w->frame=frame;w->previous=stamp;
    if(w->count<300)return;
    qsort(w->intervals,300,sizeof(w->intervals[0]),pro_rt_compare);
    double fps=(double)(frame-w->first_frame)*1000000.0/(double)(stamp-w->first);
    fprintf(logf,"STEREO_RT cadence pid=%d native_fps=%.2f intervals=300 missing=%llu p95_us=%llu p99_us=%llu max_us=%llu over40ms=%u\n",
        game,fps,(unsigned long long)w->missing,(unsigned long long)w->intervals[284],
        (unsigned long long)w->intervals[296],(unsigned long long)w->intervals[299],w->late);
    fflush(logf);
    w->first=stamp;w->first_frame=frame;w->missing=0;w->count=0;w->late=0;
}
