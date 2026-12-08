#pragma once
#include <stddef.h>
/* Freestanding PIC module: no host CRT/import and no absolute data address. */
static inline void* g6bq_memcpy(void* d,const void* s,size_t n){
    unsigned char* a=d;const unsigned char* b=s;while(n--)*a++=*b++;return d;
}
static inline void* g6bq_memset(void* d,int v,size_t n){
    unsigned char* a=d;while(n--)*a++=(unsigned char)v;return d;
}
static inline int g6bq_memcmp(const void* x,const void* y,size_t n){
    const unsigned char* a=x;const unsigned char* b=y;
    while(n--){if(*a!=*b)return (int)*a-(int)*b;++a;++b;}return 0;
}
#define memcpy g6bq_memcpy
#define memset g6bq_memset
#define memcmp g6bq_memcmp
