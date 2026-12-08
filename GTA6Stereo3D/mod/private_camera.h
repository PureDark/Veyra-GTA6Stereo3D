/* Publish native code only under the existing debugger's synchronous stop.
 * The reverse event socket is loopback-only and lives for this transaction. */
#pragma once
static int private_camera_rip_safe(uint64_t rip,uint64_t entry,size_t bytes){
#ifdef G6_ENABLE_EXTENSION_HOOKS
    for(unsigned j=0;j<G6_EXTENSION_COUNT;++j)
        if(rip>=extension_entries[j].at&&rip<extension_entries[j].resume)return 0;
#endif
#ifdef G6_ENABLE_VRIK
    if(rip>=G6V_JOB_SITE&&rip<G6V_JOB_SITE+G6V_JOB_BYTES)return 0;
#endif
    if((rip>=entry&&rip<entry+bytes)||(rip>=0xe79b4cull&&rip<0xe79b5aull))return 0;
    if(G6_ENABLE_HISTORY_OBSERVE)for(unsigned j=0;j<4;++j)
        if(rip>=history_entries[j].at&&rip<history_entries[j].resume)return 0;
    if(G6_ENABLE_CONTEXT_OBSERVE)for(unsigned j=0;j<2;++j)
        if(rip>=context_entries[j].at&&rip<context_entries[j].resume)return 0;
#if defined(G6_ENABLE_HISTORY_SPLIT) && G6_ENABLE_HISTORY_SPLIT
    for(unsigned j=0;j<sizeof(resource_entries)/sizeof(resource_entries[0]);++j)if(rip>=resource_entries[j].at&&rip<resource_entries[j].resume)return 0;
    for(unsigned j=0;j<sizeof(consumer_entries)/sizeof(consumer_entries[0]);++j)if(rip>=consumer_entries[j].at&&rip<consumer_entries[j].resume)return 0;
#endif
    return 1;
}
#ifndef G6_PRIVATE_CAMERA_RANGE_TEST
#ifndef G6_PRIVATE_CAMERA_TEST
#include <sys/select.h>
#endif
static int camera_fd=-1,camera_events=-1,camera_attached,camera_resume_required;
static int camera_command(uint32_t command,const void* body,uint32_t bytes){
    uint32_t header[3]={0xffaabbcc,command,bytes},status=0;
    int action=camera_attached&&command==0xbdbb0010&&bytes==1&&body?*(const unsigned char*)body:-1;
    // A failed ACK does not prove that the server left the game running.
    if(action==1)camera_resume_required=1;
    int ok=module_io(camera_fd,header,sizeof(header),1)&&(!bytes||module_io(camera_fd,(void*)body,bytes,1))&&
        module_io(camera_fd,&status,4,0)&&(status==0x80000000u||status==0x40000000u);
    // This also tracks the explicit go used by the optional startup trace.
    if(ok&&action==0)camera_resume_required=0;
    return ok;
}
static int private_camera_end(void){
    int ok=1;
    if(camera_attached){
        // ps5debug's stopped teardown does not run its normal resume path.
        // On this connection the server dispatches go before the next command.
        unsigned char go=0;
        if(camera_resume_required&&!camera_command(0xbdbb0010,&go,1))ok=0;
        if(!camera_command(0xbdbb0002,0,0))ok=0;
    }
    if(camera_events>=0)close(camera_events);if(camera_fd>=0)close(camera_fd);
    camera_events=camera_fd=-1;camera_attached=camera_resume_required=0;return ok;
}
static int private_camera_begin(pid_t pid,uint64_t entry,size_t bytes){
    int listener=socket(AF_INET,SOCK_STREAM,0),ok=0;
    if(listener<0)return 0;
    struct sockaddr_in address={0};address.sin_len=sizeof(address);address.sin_family=AF_INET;
    address.sin_port=htons(755);address.sin_addr.s_addr=htonl(0x7f000001);
    if(bind(listener,(struct sockaddr*)&address,sizeof(address))||listen(listener,1))goto done;
    camera_fd=socket(AF_INET,SOCK_STREAM,0);if(camera_fd<0)goto done;
    struct timeval timeout={3,0};
    setsockopt(camera_fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
    setsockopt(camera_fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
    address.sin_port=htons(744);
    if(connect(camera_fd,(struct sockaddr*)&address,sizeof(address)))goto done;
    uint32_t target=(uint32_t)pid;
    if(!camera_command(0xbdbb0001,&target,4))goto done;camera_attached=1;
    fd_set readers;FD_ZERO(&readers);FD_SET(listener,&readers);
    if(select(listener+1,&readers,0,0,&timeout)!=1)goto done;
    camera_events=accept(listener,0,0);if(camera_events<0)goto done;
    unsigned char stop=1;
    if(!camera_command(0xbdbb0010,&stop,1))goto done;
    // An exception queued before our stop must not be mistaken for a safe stop.
    char pending;if(recv(camera_events,&pending,1,MSG_PEEK|MSG_DONTWAIT)>0)goto done;
    uint32_t count=0,*threads=0;
    if(!camera_command(0xbdbb0005,0,0)||!module_io(camera_fd,&count,4,0)||!count||count>2048)goto done;
    threads=malloc(count*4);if(!threads)goto done;
    ok=module_io(camera_fd,threads,count*4,0);
    for(unsigned i=0;i<count&&ok;++i){
        unsigned char regs[176];uint64_t rip=0;
        ok=camera_command(0xbdbb0008,&threads[i],4)&&module_io(camera_fd,regs,sizeof(regs),0);
        if(ok){memcpy(&rip,regs+136,8);ok=private_camera_rip_safe(rip,entry,bytes);}
    }
    free(threads);
done:
    close(listener);
    if(!ok)private_camera_end();
    return ok;
}
#endif
