"""Check the particular A32 layout emitted by our pinned ld64."""
import ctypes as C
import os
import capstone
from build import BIN
from image32 import need

with os.add_dll_directory(str(BIN.resolve())):
    llvm=C.CDLL(str((BIN/"libLLVM-15.dll").resolve()))
for part in ("TargetInfo","Target","TargetMC","Disassembler"):
    getattr(llvm,"LLVMInitializeARM"+part)()
llvm.LLVMCreateDisasmCPU.restype=C.c_void_p
ctx=C.c_void_p(llvm.LLVMCreateDisasmCPU(b"armv6-apple-ios4.2.1",b"arm1176jzf-s",None,0,None,None))
need(ctx.value,"LLVM ARM disassembler")
md=capstone.Cs(capstone.CS_ARCH_ARM,capstone.CS_MODE_ARM)
md.detail=True


def decode(raw,pc):
    desc=C.create_string_buffer(256)
    n=llvm.LLVMDisasmInstruction(ctx,raw,C.c_uint64(4),C.c_uint64(pc),desc,C.c_size_t(256))
    ins=next(md.disasm(raw,pc),None)
    need(n==4 and ins and ins.size==4,f"invalid ARM1176 opcode {pc:#x} {raw.hex()}")
    groups={ins.group_name(g) for g in ins.groups}
    need(not groups.intersection({"neon","thumb","thumb2","v7","v8","vfp3","vfp4","armv6t2"})
         and not ins.mnemonic.startswith(("movw","movt","blx","dmb","isb","dsb","ubfx","sbfx")),
         "unsupported instruction "+ins.mnemonic)
    return ins


def scan(img):
    code={k for k,(_,_,_,f) in img.sections.items() if f&0x80000400}
    need("__text" in code and code<={"__text","__stub_helper","__symbolstub1","__picsymbolstub4"},"unknown code "+str(code))
    for _,desc,t in img.syms.values():
        if t&14: need(not desc&8,"Thumb symbol")
    va,size,off,_=img.sections["__text"]
    skip=set()
    # LC_DATA_IN_CODE kinds: 1 data, 2/3/4 jump tables 8/16/32, 5 extrema.
    # All are data inside __text: keep the 4-byte alignment and containment
    # contract, then exclude the region from instruction decoding.
    for pos,n,kind in img.literals:
        need(kind in (1,2,3,4,5) and pos%4==n%4==0 and off<=pos<pos+n<=off+size,"literal pool")
        skip.update(range(pos,pos+n,4))
    if "__stub_helper" in code:
        _,n,p,_=img.sections["__stub_helper"]
        need(n>=36 and (n-36)%12==0,"helper")
        skip.update([p+28,p+32])
        skip.update(range(p+44,p+n,12))
    if "__picsymbolstub4" in code:
        _,n,p,_=img.sections["__picsymbolstub4"]
        need(n%16==0,"PIC stub layout")
        for i in range(p,p+n,16):
            need(img.b[i:i+12]==bytes.fromhex("04c09fe50cc08fe000f09ce5"),"PIC stub")
            skip.add(i+12)
    listing={}
    for name in sorted(code):
        a,n,p,_=img.sections[name]
        need(a%4==n%4==0 and p+n<=len(img.b),"unaligned")
        for i in range(0,n,4):
            if p+i not in skip:
                listing[a+i]=decode(img.b[p+i:p+i+4],a+i)
    if img.kind==2:need(img.entry in listing,"bad entry")
    for ins in listing.values():
        if ins.id in (capstone.arm.ARM_INS_B,capstone.arm.ARM_INS_BL):
            need(ins.operands[0].imm in listing,"branch into data")
    return listing
