#include <stddef.h>
/* Compiler-emitted aggregate copies in the private image have no libc import. */
void* memcpy(void* destination,const void* source,size_t size){
    volatile unsigned char* d=destination;const volatile unsigned char* s=source;
    for(size_t i=0;i<size;++i)d[i]=s[i];return destination;
}
void* memset(void* destination,int value,size_t size){
    volatile unsigned char* d=destination;
    for(size_t i=0;i<size;++i)d[i]=(unsigned char)value;return destination;
}
