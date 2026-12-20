#include "fetch.h"
static int discard(void *ctx,const char *data,size_t n){
    (void)ctx;(void)data;(void)n;return 1;
}
int main(int argc,char **argv){
    if(argc!=3 || curl_global_init(CURL_GLOBAL_DEFAULT))return 2;
    Transfer t={0,discard,NULL};
    int failed=fetch(argv[1],argv[2],&t);
    curl_global_cleanup();
    return failed;
}
