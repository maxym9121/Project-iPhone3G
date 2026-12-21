#ifndef RESEARCH_MEMSTR_H
#define RESEARCH_MEMSTR_H

typedef __SIZE_TYPE__ mem_size;
/* Non-overlapping copy; strings terminate at the first zero byte. */
#define MEMSTR_DECL(suffix) \
    void *mem_copy_##suffix(void *, const void *, mem_size); \
    void *mem_fill_##suffix(void *, int, mem_size); \
    mem_size mem_length_##suffix(const char *); \
    int mem_compare_##suffix(const char *, const char *)
MEMSTR_DECL(c);
MEMSTR_DECL(a32);
#undef MEMSTR_DECL
#endif
