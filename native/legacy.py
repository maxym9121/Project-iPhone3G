"""Manifest-driven ARMv6 projects. All paths relative to repository root."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import plistlib
import re
from pathlib import Path
from struct import pack
import subprocess as sp
from audit import signature
from build import BIN, LDID, run, link
from image32 import Image, need
from isa import scan
from package import archive

API=json.loads(Path("compat/api.json").read_text())
FORMAT={"app","console","static","dynamic"}


def member(name,body):
    need(len(name)<=16,"ar name")
    body+=b"\n"*(-len(body)%8)
    return f"{name:<16}{0:<12}{0:<6}{0:<6}{'100644':<8}{len(body):<10}`\n".encode()+body


def static_lib(objects):
    # BSD ranlib index: offsets point to each member header.
    table=[]
    names=b""
    body=b""
    for i,path in enumerate(objects):
        data=path.read_bytes()
        for name in sorted(Image(data).exports):
            table.append((len(names),len(body)))
            names+=name.encode()+b"\0"
        body+=member(f"part{i}.o",data)
    def index(base):
        return member("__.SYMDEF",pack("<I",len(table)*8)+
                      b"".join(pack("<II",n,p+base) for n,p in table)+pack("<I",len(names))+names)
    return b"!<arch>\n"+index(8+len(index(0)))+body


def deb(dest,name,payload):
    control=(f"Package: local.legacy.{name.lower()}\nVersion: 1.2-1\nArchitecture: iphoneos-arm\n"
             f"Maintainer: Project-iPhone3G <noreply@localhost>\nDescription: ARMv6 probe {name}\n")
    with dest.open("wb") as f:
        f.write(b"!<arch>\n")
        for key,data in [("debian-binary",b"2.0\n"),
                         ("control.tar.gz",archive({"./control":(0o644,control.encode())})),
                         ("data.tar.gz",archive(payload))]:
            f.write(f"{key:<16}{0:<12}{0:<6}{0:<6}{'100644':<8}{len(data):<10}`\n".encode())
            f.write(data+b"\n"*(len(data)%2))


class Workspace:
    def __init__(self,file,config="release",sdk=None,opt=None,out=None):
        self.root=file.parent
        self.projects=json.loads(file.read_text())
        # `out` isolates research builds (parallel subagents) from the
        # standard out/platform tree; the default keeps byte-identical paths.
        self.out=Path(out) if out else Path("out/platform")/config/self.root.name
        self.out.mkdir(parents=True,exist_ok=True)
        self.debug=config=="debug"
        self.opt=opt
        self.sdk=sdk
        self.done={}
        self.stubs={}
        for name,p in self.projects.items():
            need(re.fullmatch("[A-Za-z][A-Za-z0-9_]{0,40}",name) and p["kind"] in FORMAT,"project")
            need(all(lib in API for lib in p.get("libs",[])),"unknown API")

    def order(self,name,stack=()):
        need(name not in stack,"dependency cycle")
        for dep in self.projects[name].get("deps",[]):
            need(self.projects[dep]["kind"] in ("dynamic","static"),"non-library dependency")
            yield from self.order(dep,stack+(name,))
        yield name

    def dest(self,name):
        kind=self.projects[name]["kind"]
        d=self.out/name
        return {"app":d/(name+".app")/name,"console":d/name,
                "static":d/("lib"+name+".a"),"dynamic":d/("lib"+name+".dylib")}[kind]

    def compile(self,src,dest,name):
        need(src.suffix in (".c",".m",".cc",".cpp",".mm",".s",".S"),"language")
        flags=["-O0","-g",f"-fdebug-prefix-map={Path.cwd().as_posix()}=/src"] if self.debug else [self.opt or "-Os"]
        if any(src == self.root / item or src == Path(item)
               for item in self.projects.get(name, {}).get("no_builtin_sources", [])):
            flags+=["-fno-builtin"]
        if src.suffix in (".cpp",".cc",".mm"):
            flags+=["-std=c++11","-nostdinc++","-Wno-stdlibcxx-not-found","-fno-rtti","-fno-threadsafe-statics"]
        if src.suffix not in (".s",".S"):
            flags+=["-ffreestanding","-fno-exceptions","-fno-stack-protector","-fno-unwind-tables",
                    "-Icompat",f'-DTEST_NAME="{name}"',"-Werror"]
            flags+=["-isysroot",self.sdk] if self.sdk else ["-nostdinc"]
            if self.projects.get(name,{}).get("no_strict_aliasing"):
                flags+=["-fno-strict-aliasing"]
            flags+=["-D"+d for d in self.projects.get(name,{}).get("defines",[])]
            flags+=["-I"+str(self.root/inc) for inc in self.projects.get(name,{}).get("include_dirs",[])]
        run(BIN/"clang.exe","-target","armv6-apple-ios4.2.1","-mcpu=arm1176jzf-s","-marm",
            *flags,"-c",src,"-o",dest)
        need(Image(dest.read_bytes()).kind==1,"object")
        # ld64 writes N_OSO object mtimes into debug maps.
        import os
        os.utime(dest,(946684800,946684800))
        return dest

    def system(self,lib):
        install,names=API[lib]
        if self.sdk:
            return self.sdk/install[1:]
        if lib not in self.stubs:
            d=self.out/"_link_only"
            d.mkdir(exist_ok=True)
            src=d/(lib+".s")
            src.write_text(".text\n.arm\n.align 2\n"+"".join(
                f".globl {s}\n{s}:\n bx lr\n" for s in names.split()))
            stub=src.with_suffix(".dylib")
            link(stub,"-dylib","-install_name",install,self.compile(src,src.with_suffix(".o"),lib))
            self.stubs[lib]=stub
        return self.stubs[lib]

    def build(self,name):
        for key in self.order(name):
            if key in self.done: continue
            p=self.projects[key]
            dst=self.dest(key)
            dst.parent.mkdir(parents=True,exist_ok=True)
            d=self.out/key
            # Independent object paths. Preserve link order for deterministic output.
            with ThreadPoolExecutor(max_workers=4) as pool:
                tasks = [pool.submit(self.compile, self.root/src, d/f"{i}.o", key)
                         for i, src in enumerate(p["sources"])]
                objs = [task.result() for task in tasks]
            if p["kind"]=="static":
                dst.write_bytes(static_lib(objs))
            else:
                libs=list(dict.fromkeys(["System"]+p.get("libs",[])))
                opts=["-segalign","0x1000","-no_encryption"]
                if self.debug: opts+=["-oso_prefix",str(Path.cwd())+"/"]
                if p["kind"]=="dynamic":
                    opts+=["-dylib","-install_name","/usr/lib/"+dst.name]
                else:
                    opts+=["-e","_start","-no_pie",self.compile(Path("native/start.s"),d/"start.o",key)]
                if p["kind"]=="app":
                    (dst.parent/"Info.plist").write_bytes(self.plist(key))
                link(dst,*opts,*objs,*(self.dest(x) for x in p.get("deps",[])),*(self.system(x) for x in libs))
                self.sign(key)
                self.verify(key)
            self.done[key]=dst
        return self.dest(name)

    def plist(self,key):
        return plistlib.dumps(dict(CFBundleExecutable=key,CFBundleIdentifier="local.legacy."+key.lower(),
            CFBundleName=key,CFBundlePackageType="APPL",CFBundleVersion="1",MinimumOSVersion="4.2.1",UIDeviceFamily=[1]))

    def sign(self,name):
        need(self.projects[name]["kind"]!="static","static archive")
        run(LDID,"-S","-Cadhoc","-Hsha1",self.dest(name))

    def verify(self,name):
        dst=self.dest(name)
        p=self.projects[name]
        b=dst.read_bytes()
        if p["kind"]=="static":
            objs=[dst.parent/f"{i}.o" for i in range(len(p["sources"]))]
            need(b==static_lib(objs),"static archive mismatch")
            return
        obj=Image(b)
        need(obj.kind==(6 if p["kind"]=="dynamic" else 2) and obj.target==0x40201,"target")
        need(set(obj.commands)<={1,2,5,11,12,13,14,27,29,30,34,37,38,41,0x80000022},"unexpected load command")
        if obj.kind==6: need(obj.install=="/usr/lib/"+dst.name,"install name")
        else: need(obj.entry==obj.syms["_start"][0],"entry")
        signature(b,*obj.signature)
        code=scan(obj)
        allowed={API[x][0]:set(API[x][1].split()) for x in ["System"]+p.get("libs",[])}
        for dep in p.get("deps",[]):
            if self.projects[dep]["kind"]=="dynamic":
                im=Image(self.dest(dep).read_bytes())
                allowed[im.install]=im.exports
        need(set(obj.deps)<=allowed.keys(),"library")
        for symbol,dylib in obj.imports.items():
            need(symbol in allowed.get(dylib,()),"unknown import "+symbol)
        run(BIN/"machocheck.exe",dst)
        bindings=sp.check_output([BIN/"dyldinfo.exe","-bind","-lazy_bind",dst],text=True)
        bound={line.split()[-1] for line in bindings.splitlines() if line.startswith("__DATA")}
        expected=set(obj.imports)
        if "__stub_helper" not in obj.sections and "dyld_stub_binder" not in bound:
            expected.discard("dyld_stub_binder")
        need(bound==expected,"bindings")
        print(name,len(code),"A32",len(obj.imports),"imports")
        return obj

    def package(self,name):
        files={}
        for key in self.order(name):
            kind=self.projects[key]["kind"]
            self.verify(key)
            path=self.dest(key)
            if kind=="static":continue
            if kind=="app":
                folder="./Applications/"+key+".app/"
                files[folder]=(0o755,None)
                files[folder+"Info.plist"]=(0o644,self.plist(key))
                target=folder+key
            else:
                target=("./usr/lib/" if kind=="dynamic" else "./usr/bin/")+path.name
            files[target]=(0o755,path.read_bytes())
            if notice:=self.projects[key].get("copyright"):
                doc=f"./usr/share/doc/local.legacy.{key.lower()}/copyright"
                files[doc]=(0o644,(self.root/notice).read_bytes())
        need(files,"nothing to package")
        dest=self.out/(name+".deb")
        deb(dest,name,files)
        return dest


def main():
    cli=argparse.ArgumentParser()
    cli.add_argument("action",choices=["new","build","verify","sign","package","all"])
    cli.add_argument("name")
    cli.add_argument("--file",type=Path,default=Path("diagnostics/projects.json"))
    cli.add_argument("--config",choices=["debug","release"],default="release")
    cli.add_argument("--sdk",type=Path)
    args=cli.parse_args()
    if args.action=="new":
        need(re.fullmatch("[A-Za-z][A-Za-z0-9_]{0,40}",args.name),"name")
        dest=Path("projects")/args.name
        dest.mkdir(parents=True)
        (dest/"projects.json").write_text(json.dumps({args.name:dict(kind="console",sources=["main.c"])},indent=2))
        (dest/"main.c").write_text('#include "legacy.h"\nint main(void){return puts(TEST_NAME)<0;}\n')
        return
    w=Workspace(args.file,args.config,args.sdk)
    for name in w.projects if args.name=="*" else [args.name]:
        if args.action=="all":
            w.build(name)
            if w.projects[name]["kind"]!="static":print(w.package(name))
        else:
            print(getattr(w,args.action)(name))

if __name__=="__main__":main()
