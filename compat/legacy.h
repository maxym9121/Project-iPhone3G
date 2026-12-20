#pragma once
/* Manifest of sources and verification levels in SDK_COMPATIBILITY.md. */
#ifdef __cplusplus
extern "C" {
#endif
typedef __SIZE_TYPE__ legacy_size;
int puts(const char *);
void exit(int);
void *malloc(legacy_size);
void free(void *);
typedef struct __sFILE FILE;
FILE *tmpfile(void);
int fputc(int, FILE *);
int fgetc(FILE *);
int fseek(FILE *, long, int);
int fclose(FILE *);
int socket(int, int, int);
int close(int);
typedef struct _opaque_pthread_t *pthread_t;
typedef struct _opaque_pthread_attr_t pthread_attr_t;
int pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
typedef struct sqlite3 sqlite3;
int sqlite3_open(const char *, sqlite3 **);
int sqlite3_close(sqlite3 *);
int sqlite3_exec(sqlite3 *, const char *, int (*)(void *,int,char **,char **), void *,char **);
const char *zlibVersion(void);
struct __CFAllocator;
typedef const struct __CFString *CFStringRef;
CFStringRef CFStringCreateWithCString(const struct __CFAllocator *,const char *,unsigned int);
long CFStringGetLength(CFStringRef);
void CFRelease(const void *);
typedef struct CGColorSpace *CGColorSpaceRef;
CGColorSpaceRef CGColorSpaceCreateDeviceRGB(void);
legacy_size CGColorSpaceGetNumberOfComponents(CGColorSpaceRef);
void CGColorSpaceRelease(CGColorSpaceRef);
const unsigned char *glGetString(unsigned int);
unsigned int glGetError(void);
#ifdef __OBJC__
Class objc_getClass(const char *);
const char *class_getName(Class);
SEL sel_registerName(const char *);
const char *sel_getName(SEL);
@interface NSObject
+ (id)alloc;
- (id)init;
- (void)release;
@end
@interface NSAutoreleasePool : NSObject
- (void)drain;
@end
@interface NSString : NSObject
+ (id)stringWithUTF8String:(const char *)bytes;
- (unsigned int)length;
@end
@interface CALayer : NSObject
+ (id)layer;
- (void)setOpacity:(float)value;
- (float)opacity;
@end
@interface EAGLContext : NSObject
- (id)initWithAPI:(unsigned int)api;
+ (signed char)setCurrentContext:(EAGLContext *)context;
@end
@interface UIApplication : NSObject
+ (UIApplication *)sharedApplication;
@end
int UIApplicationMain(int, char **, NSString *, NSString *);
#endif
#ifdef __cplusplus
}
#endif

