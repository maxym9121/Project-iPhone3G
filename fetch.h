#include <curl/curl.h>
#include <stdio.h>
typedef struct {
    size_t bytes;
    int (*consume)(void *,const char *,size_t);
    void *ctx;
} Transfer;
static size_t receive(char *s,size_t a,size_t b,void *opaque){
    Transfer *t=opaque;
    size_t n=a*b;
    if(n>524288-t->bytes || !t->consume(t->ctx,s,n))return 0;
    t->bytes+=n;
    return n;
}
static int fetch(const char *url,const char *ca,Transfer *t){
    CURL *c=curl_easy_init();
    if(!c)return 1;
    CURLcode rc;
    long status=0;
    double dns=0,tcp=0,tls=0,total=0;
#define SET(k,v) do{rc=curl_easy_setopt(c,CURLOPT_##k,v);if(rc)goto done;}while(0)
    SET(URL,url);
    SET(PROTOCOLS_STR,"https");
    SET(DISALLOW_USERNAME_IN_URL,1L);
    SET(PROXY,"");
    SET(FOLLOWLOCATION,0L);
    SET(SSL_VERIFYPEER,1L);
    SET(SSL_VERIFYHOST,2L);
    SET(SSLVERSION,(long)CURL_SSLVERSION_TLSv1_2);
    SET(CAINFO,ca);
    SET(HTTP_VERSION,(long)((curl_version_info(CURLVERSION_NOW)->features&CURL_VERSION_HTTP2)?CURL_HTTP_VERSION_2TLS:CURL_HTTP_VERSION_1_1));
    SET(TIMEOUT,25L);
    SET(CONNECTTIMEOUT,10L);
    SET(FAILONERROR,1L);
    SET(WRITEFUNCTION,receive);
    SET(WRITEDATA,t);
    rc=curl_easy_perform(c);
    curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);
    curl_easy_getinfo(c,CURLINFO_NAMELOOKUP_TIME,&dns);
    curl_easy_getinfo(c,CURLINFO_CONNECT_TIME,&tcp);
    curl_easy_getinfo(c,CURLINFO_APPCONNECT_TIME,&tls);
    curl_easy_getinfo(c,CURLINFO_TOTAL_TIME,&total);
done:
    if(rc || status!=200)fprintf(stderr,"curl=%d http=%ld %s\n",(int)rc,status,curl_easy_strerror(rc));
    else fprintf(stderr,"dns_ms,tcp_ms,tls_ms,total_ms,bytes\n%.4f,%.4f,%.4f,%.4f,%lu\n",
        dns*1000,(tcp-dns)*1000,(tls-tcp)*1000,total*1000,(unsigned long)t->bytes);
    curl_easy_cleanup(c);
    return rc || status!=200;
#undef SET
}
