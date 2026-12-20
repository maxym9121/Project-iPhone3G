#ifndef STREAM_H
#define STREAM_H
#include <stddef.h>
typedef void (*emit_fn)(void *,int,const char *);
typedef struct {
    char buf[1025],quote;
    int tag,overflow;
    size_t n;
} Parser;
static void flush_token(Parser *p,emit_fn emit,void *ctx){
    p->buf[p->n]=0;
    if(p->n && !p->overflow) emit(ctx,p->tag,p->buf);
    p->n=p->overflow=0;
}
static void feed(Parser *p,const char *s,size_t len,emit_fn emit,void *ctx){
    while(len--){
        char c=*s++;
        if(!p->tag && c=='<'){
            flush_token(p,emit,ctx); p->tag=1; continue;
        }
        if(p->tag){
            if(p->quote){ if(c==p->quote)p->quote=0; }
            else if(c==34 || c==39)p->quote=c;
            else if(c=='>'){flush_token(p,emit,ctx);p->tag=0;continue;}
        }
        if(p->n==1024){
            if(p->tag){p->overflow=1;continue;}
            flush_token(p,emit,ctx);
        }
        p->buf[p->n++]=c?c:' ';
    }
}
#endif
