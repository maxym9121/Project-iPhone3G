"""Run from the repository root with Python 3.11+."""
from pathlib import Path
import subprocess as sp
import plistlib

BIN = Path(".local/cross/bin/all-apple/bin")
LDID = Path(".local/ldid.exe").resolve()
OUT = Path("out/native")
APP = OUT/"Mini.app"
LIBS = {
    "/usr/lib/libSystem.B.dylib": ["_exit", "_puts", "dyld_stub_binder"],
    "/usr/lib/libobjc.A.dylib": ["_objc_msgSend", "__objc_empty_cache", "__objc_empty_vtable"],
    "/System/Library/Frameworks/Foundation.framework/Foundation": [
        "_OBJC_CLASS_$_NSObject", "_OBJC_METACLASS_$_NSObject",
        "_OBJC_CLASS_$_NSAutoreleasePool", "_OBJC_CLASS_$_NSString"],
    "/System/Library/Frameworks/UIKit.framework/UIKit": [
        "_UIApplicationMain", "_OBJC_CLASS_$_UIWindow", "_OBJC_CLASS_$_UILabel", "_OBJC_CLASS_$_UIColor"],
}
def run(*args):
    sp.run([str(x) for x in args],check=True)

def compile_obj(src):
    dest = OUT/(Path(src).stem+".o")
    run(BIN/"clang.exe","-target","armv6-apple-ios4.2.1","-mcpu=arm1176jzf-s","-marm",
        "-Os","-ffreestanding","-fno-stack-protector","-fno-unwind-tables",
        "-fno-exceptions","-nostdinc","-c",src,"-o",dest)
    return dest

def link(dest,*args):
    run(BIN/"ld.exe","-arch","armv6","-iphoneos_version_min","4.2.1","-Z","-o",dest,*args)

def build():
    APP.mkdir(parents=True,exist_ok=True)
    stubs=[]
    for i,(install,names) in enumerate(LIBS.items()):
        src=OUT/f"stub{i}.s"
        src.write_text(".text\n.arm\n.align 2\n"+"".join(f".globl {n}\n{n}:\n bx lr\n" for n in names))
        stub=src.with_suffix(".dylib")
        link(stub,"-dylib","-install_name",install,compile_obj(src))
        stubs.append(stub)
    start=compile_obj("native/start.s")
    for dest,source,libs in [(OUT/"hello","hello.c",stubs[:1]),(APP/"Mini","mini.m",stubs)]:
        link(dest,"-e","_start","-no_pie","-segalign","0x1000","-no_encryption","-pagezero_size","0x1000",start,compile_obj("native/"+source),*libs)
        run(LDID,"-S","-Cadhoc","-Hsha1",dest)
        run(LDID,"-h",dest)
    (APP/"Info.plist").write_bytes(plistlib.dumps(dict(
        CFBundleExecutable="Mini",CFBundleIdentifier="local.legacy.mini",
        CFBundleName="Mini",CFBundlePackageType="APPL",CFBundleVersion="1",
        MinimumOSVersion="4.2.1",UIDeviceFamily=[1])))

if __name__=="__main__":
    build()
