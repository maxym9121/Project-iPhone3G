/* Text mode, no embedded engine or secondary resource requests. */
#include "fetch.h"
#include "stream.h"
#include <ctype.h>
#include <string.h>
typedef struct {
    Parser parser;
    char text[131072],skip[16];
    size_t n;
    int full;
} Reader;
static Reader page;
static void append(Reader *r,const char *s){
    while(*s){
        unsigned char c=*s++;
        if(r->n==sizeof r->text-1){r->full=1;return;}
        if(c=='\n'||(c>=32 && c!=127))r->text[r->n++]=c;
    }
}
static const char *spaces(const char *s){
    while(isspace((unsigned char)*s))s++;
    return s;
}
static const char *word(const char *s,char *dst,size_t cap){
    size_t n=0;
    while(*s && !isspace((unsigned char)*s) && *s!='=' && *s!='/'){
        if(n+1<cap)dst[n++]=(char)tolower((unsigned char)*s);
        s++;
    }
    dst[n]=0;
    return s;
}
static void attr(const char *s,const char *wanted,char *out){
    char key[64];
    *out=0;
    while(*(s=spaces(s))){
        const char *end=word(s,key,sizeof key);
        if(end==s)return;
        s=spaces(end);
        if(*s!='=')continue;
        s=spaces(s+1);
        char q=(*s==34||*s==39)?*s++:0;
        const char *v=s;
        while(*s && (q?*s!=q:!isspace((unsigned char)*s)))s++;
        if(!strcmp(key,wanted)){
            memcpy(out,v,s-v);out[s-v]=0;return;
        }
        if(q && *s)s++;
    }
}
static void token(void *ctx,int tag,const char *s){
    Reader *r=ctx;
    if(!tag){if(!*r->skip)append(r,s);return;}
    char name[32],value[1025];
    int close=*s=='/';
    s=word(s+close,name,sizeof name);
    if(*r->skip){
        if(close && !strcmp(name,r->skip))*r->skip=0;
        return;
    }
    if(close)return;
    attr(s,"style",value);
    if(!strcmp(name,"script")||!strcmp(name,"style")||!strcmp(name,"iframe")||
       !strcmp(name,"nav")||!strcmp(name,"aside")||!strcmp(name,"head")||
       ((!strcmp(name,"div")||!strcmp(name,"span")) &&
       (strstr(value,"display:none")||strstr(value,"display: none")))){
        strcpy(r->skip,name);return;
    }
    if(!strcmp(name,"br")||!strcmp(name,"p")||!strcmp(name,"li")||!strcmp(name,"div"))append(r,"\n");
    if(name[0]=='h' && name[1]>='1' && name[1]<='6')append(r,"\n# ");
    if(!strcmp(name,"a")){
        attr(s,"href",value);
        if(!strncmp(value,"https://",8)||(*value=='/' && value[1]!='/')){
            append(r," [");append(r,value);append(r,"] ");
        }
    }
    if(!strcmp(name,"img")||!strcmp(name,"input")){
        attr(s,*name=='i' && name[1]=='m'?"alt":"name",value);
        append(r,name[1]=='m'?" [image: ":" [field: ");append(r,value);append(r,"] ");
    }
}
static int consume(void *ctx,const char *s,size_t n){
    Reader *r=ctx;
    feed(&r->parser,s,n,token,r);
    return 1;
}
static int save(const char *file,const char *mode,const char *value){
    FILE *f=fopen(file,mode);
    if(!f)return 1;
    int err=fprintf(f,"%s\n",value)<0;
    return fclose(f)||err;
}
int main(int argc,char **argv){
    if(argc==1){
        char b[37];size_t n,total=0;
        while((n=fread(b,1,sizeof b,stdin))){
            if((total+=n)>524288)return 2;
            consume(&page,b,n);
        }
        if(ferror(stdin))return 2;
    }else{
        if(argc<3 || argc>4 || strlen(argv[1])>2048 || strpbrk(argv[1],"\r\n") ||
           (argc==4 && strcmp(argv[3],"--bookmark")))return 2;
        if(curl_global_init(CURL_GLOBAL_DEFAULT))return 1;
        Transfer t={0,consume,&page};
        int failed=fetch(argv[1],argv[2],&t);
        curl_global_cleanup();
        if(failed)return 1;
    }
    if(!page.parser.tag)flush_token(&page.parser,token,&page);
    if(page.full)fprintf(stderr,"truncated\n");
    puts(page.text);
    if(argc>1){
        if(save("last.txt","wb",page.text)||save("history.txt","ab",argv[1])||
            (argc==4 && save("bookmarks.txt","ab",argv[1])))return 3;
    }
    return 0;
}
