"""Experimental function harness, no host syscall passthrough or initializers."""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess as sp
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_INTR
from unicorn.arm_const import (UC_CPU_ARM_1176,UC_ARM_REG_R0,UC_ARM_REG_R1,
    UC_ARM_REG_R2,UC_ARM_REG_R3,UC_ARM_REG_R12,UC_ARM_REG_SP,UC_ARM_REG_LR,
    UC_ARM_REG_FPEXC,UC_ARM_REG_CPSR,UC_ARM_REG_PC)
from build import BIN
from image32 import Image, cache_index, need

REGS=(UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3)
BASE=0x100000
END=0x80000
BUF=0x81000


class Harness:
    def __init__(self,root):
        self.root=root.resolve()
        self.cpu=u=Uc(UC_ARCH_ARM,UC_MODE_ARM)
        u.ctl_set_cpu_model(UC_CPU_ARM_1176)
        u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
        u.mem_map(END,0x20000)
        self.next=BASE
        self.loaded={}
        self.trace=[]
        u.hook_add(UC_HOOK_INTR,self.interrupt)

    def interrupt(self,u,number,_):
        # This is a deterministic fixture, not a call into the host OS.
        pc=u.reg_read(UC_ARM_REG_PC)
        call=u.reg_read(UC_ARM_REG_R12)
        need(number==2 and call==20 and bytes(u.mem_read(pc-4,4))==bytes.fromhex("800000ef"),
             f"unsupported trap {number} r12={call}")
        self.trace.append("mock getpid")
        u.reg_write(UC_ARM_REG_R0,314)
        u.reg_write(UC_ARM_REG_CPSR,u.reg_read(UC_ARM_REG_CPSR)&~(1<<29))

    def load(self,name):
        if name in self.loaded:return
        need(name.startswith("/") and len(self.loaded)<128,"absolute install name required")
        p=(self.root/name[1:]).resolve()
        need(p.is_relative_to(self.root) and p.is_file(),"missing "+name)
        img=Image(p.read_bytes())
        need(img.kind==6 and img.install==name,"unexpected dylib id")
        need(0x80000022 in img.commands or 34 in img.commands,"requires compressed dyld info")
        # ld64's decoder handles the original dyld bytecode. Only apply pointer records.
        lines=sp.check_output([BIN/"dyldinfo.exe","-arch","armv6","-rebase","-bind","-lazy_bind","-export",p],
                              text=True,timeout=30).splitlines()
        exports={s:v+(1 if d&8 else 0) for s,(v,d,t) in img.syms.items() if s in img.exports}
        records=[]
        mode=None
        for line in lines:
            if line.startswith("rebase information"):mode="rebase"
            elif line.startswith("bind information"):mode="bind"
            elif line.startswith("lazy binding information"):mode="lazy"
            elif line.startswith("export information"):mode="export"
            cols=line.split()
            if mode=="export" and len(cols)>=2 and cols[0].startswith("0x"):
                exports.setdefault(cols[1],int(cols[0],16))
            if cols and cols[0].startswith("__"):
                need(mode in ("bind","lazy","rebase") and len(cols)>=5,"record")
                records.append((mode,cols))
        lo=min(a for a,_,_,_ in img.segs)
        hi=max(a+size for a,size in img.vm)
        span=(hi-lo+4095)&~4095
        need(0<span<=0x4000000 and self.next+span<0x20000000,"image span")
        slide=self.next-lo
        self.cpu.mem_map(self.next,span)
        self.next+=span+4096
        for va,off,n,_ in img.segs:
            if n:self.cpu.mem_write(va+slide,img.b[off:off+n])
        self.loaded[name]={key:slide+val for key,val in exports.items()}
        self.trace.append((name,hashlib.sha256(img.b).hexdigest(),slide))
        for mode,cols in records:
            ptr=int(cols[2],16)+slide
            need(lo+slide<=ptr<=hi+slide-4 and ptr%4==0,"pointer bounds")
            if mode=="rebase":
                need(cols[3]=="pointer","unsupported relocation type")
                old=struct.unpack("<I",self.cpu.mem_read(ptr,4))[0]
                self.cpu.mem_write(ptr,struct.pack("<I",old+slide))
                self.trace.append("rebase")
            else:
                sym=cols[-1]
                lib=img.imports.get(sym)
                need(lib in img.deps,"unresolved ordinal "+sym)
                if mode=="bind":need(cols[3]=="pointer","unsupported bind type")
                addend=int(cols[4],0) if mode=="bind" else 0
                # Lazy entries are bound eagerly, so the helper must never run.
                if sym=="dyld_stub_binder":
                    self.cpu.mem_write(ptr,bytes(4))
                    self.trace.append("unused lazy resolver")
                    continue
                self.load(lib)
                need(sym in self.loaded[lib],"missing export "+sym)
                self.cpu.mem_write(ptr,struct.pack("<I",self.loaded[lib][sym]+addend))
                self.trace.append((mode,sym))

    def cache(self,name):
        # Only for a readable old cache with unslid, prebound pointers.
        b=self.root.read_bytes()
        index=cache_index(b)
        image=Image(b,index[name])
        off,count=struct.unpack_from("<II",b,16)
        mapped=0
        for i in range(count):
            va,size,pos,_,_=struct.unpack_from("<QQQII",b,off+32*i)
            mapped+=size
            need(va%4096==size%4096==0 and pos+size<=len(b) and mapped<=512*1024**2,"cache bounds")
            self.cpu.mem_map(va,size)
            self.cpu.mem_write(va,b[pos:pos+size])
        self.loaded[name]={s:v+(1 if d&8 else 0) for s,(v,d,t) in image.syms.items() if s in image.exports}
        self.trace.append(("cache",name,hashlib.sha256(b).hexdigest()))

    def call(self,name,sym,*words):
        need(len(words)<=4 and sym in self.loaded[name],"missing entry "+sym)
        u=self.cpu
        for reg,val in zip(REGS,words):u.reg_write(reg,val)
        u.reg_write(UC_ARM_REG_SP,0x9f000)
        u.reg_write(UC_ARM_REG_LR,END)
        u.emu_start(self.loaded[name][sym],END,timeout=2000000,count=200000)
        need(u.reg_read(UC_ARM_REG_PC)==END and u.reg_read(UC_ARM_REG_SP)==0x9f000,"did not return cleanly")
        return tuple(u.reg_read(r) for r in REGS[:2])


def exercise(h,name,op):
    data=b"ARM1176-test"
    h.cpu.mem_write(BUF,data+b"\0")
    dst=BUF+256
    if op=="strlen":need(h.call(name,"_strlen",BUF)[0]==len(data),"length")
    elif op=="memcpy":
        need(h.call(name,"_memcpy",dst,BUF,len(data))[0]==dst and h.cpu.mem_read(dst,len(data))==data,"copy")
    elif op=="memset":
        need(h.call(name,"_memset",dst,65,17)[0]==dst and h.cpu.mem_read(dst,17)==b"A"*17,"fill")
    elif op=="fabs":
        need(h.call(name,"_fabs",0,0xc0040000)==(0,0x40040000),"fabs")
    else: raise ValueError(op)


if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("root",type=Path)
    cli.add_argument("image")
    cli.add_argument("function",choices=["strlen","memcpy","memset","fabs"])
    args=cli.parse_args()
    h=Harness(args.root)
    if args.root.is_file():h.cache(args.image)
    else:h.load(args.image)
    print(h.trace)
    exercise(h,args.image,args.function)
    print(args.function,"matched reference result")
