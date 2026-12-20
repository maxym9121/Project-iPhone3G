"""Strict checks for the two fixed ARM images produced by build.py."""
import hashlib
import struct
import subprocess
import sys
from pathlib import Path
import capstone
from build import BIN, OUT, APP, LIBS
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from check import check


def require(ok, message):
    if not ok:
        raise ValueError(message)


def signature(b, off, size):
    # Verify embedded ad-hoc CodeDirectory hashes, not a certificate chain.
    magic,length,count=struct.unpack_from(">3I",b,off)
    require(magic==0xfade0cc0 and length<=size and count>=1,"superblob")
    slot,delta=struct.unpack_from(">II",b,off+12)
    cd=off+delta
    magic,n,version,flags,h,ident,special,pages,limit,width,algo,_,shift=struct.unpack_from(">9I4B",b,cd)
    require(slot==0 and magic==0xfade0c02 and flags&2 and limit==off and
            delta+n<=length and h+20*pages<=n and (width,algo,shift)==(20,1,12)
            and pages==(limit+4095)//4096,"CodeDirectory")
    for i in range(pages):
        digest=hashlib.sha1(b[i*4096:min(limit,(i+1)*4096)]).digest()
        require(digest==b[cd+h+i*20:cd+h+(i+1)*20],"page hash")
    return f"ad hoc SHA1 v{version:x}, {pages} pages, CDHash {hashlib.sha1(b[cd:cd+n]).hexdigest()}"


def instructions(b,sections,literals,base):
    # Clang records literal pools in LC_DATA_IN_CODE. ld64 also creates
    # a helper with two literal words and a bind offset per lazy stub.
    start,length,off=sections["__stub_helper"]
    require(length>=36 and (length-36)%12==0,"helper layout")
    skip={off+28,off+32}|set(range(off+44,off+length,12))
    va,size,pos=sections["__text"]
    for p,n,kind in literals:
        require(kind==1 and p%4==n%4==0 and pos<=p<p+n<=pos+size,"literal pool")
        skip.update(range(p,p+n,4))
    md=capstone.Cs(capstone.CS_ARCH_ARM,capstone.CS_MODE_ARM)
    allowed=set("mov ldr add bic bl b push lsr pop str sub orr strd".split())
    listing={}
    for name in ("__text","__stub_helper","__symbolstub1"):
        va,size,pos=sections[name]
        require(va==base+pos and va%4==size%4==0,"A32 alignment")
        for p in range(pos,pos+size,4):
            if p in skip: continue
            ins=next(md.disasm(b[p:p+4],base+p),None)
            require(ins and ins.size==4 and ins.mnemonic in allowed,f"unexpected A32 word at {base+p:x}")
            listing[ins.address]=ins.mnemonic+" "+ins.op_str
    for line in listing.values():
        if line.startswith(("bl #","b #")):
            require(int(line.split("#")[1],0) in listing,"branch outside code")
    return listing


def audit(path):
    b=path.read_bytes()
    check(b,True)
    gui=path.name=="Mini"
    deps=[]; sections={}; symbols={}; imports={}; commands=[]; code=set()
    p=28
    for _ in range(struct.unpack_from("<I",b,16)[0]):
        cmd,n=struct.unpack_from("<II",b,p)
        commands.append(cmd)
        if cmd==1:
            seg,addr,sz,fo,fs,maxp,prot,cnt=struct.unpack_from("<16s7I",b,p+8)
            require(fo+fs<=len(b) and fs<=sz and prot!=7,"segment")
            if seg.rstrip(b"\0")==b"__TEXT": base=addr
            for j in range(cnt):
                name,_,a,l,o,_,_,_,flags=struct.unpack_from("<16s16s7I",b,p+56+j*68)
                name=name.rstrip(b"\0").decode()
                sections[name]=(a,l,o)
                if flags&0x80000400: code.add(name)
        elif cmd==12:
            deps.append(b[p+24:p+n].split(b"\0")[0].decode())
        elif cmd==14:
            require(b[p+12:p+n].rstrip(b"\0")==b"/usr/lib/dyld","dyld")
        elif cmd==0x25:
            require(struct.unpack_from("<II",b,p+8)==(0x40201,0x40201),"target")
        elif cmd==5:
            require(n==84 and struct.unpack_from("<II",b,p+8)==(1,17),"thread")
            entry,cpsr=struct.unpack_from("<II",b,p+76)
            require(not cpsr&32,"Thumb state")
        elif cmd==2: table=struct.unpack_from("<4I",b,p+8)
        elif cmd==41:
            a,l=struct.unpack_from("<II",b,p+8)
            literals=list(struct.iter_unpack("<IHH",b[a:a+l]))
        elif cmd==29:
            sig=signature(b,*struct.unpack_from("<II",b,p+8))
        p+=n
    require(commands==[1]*4+[0x80000022,2,11,14,27,37,5]+[12]*(4 if gui else 1)+[38,41,29],"load command layout")
    require(code=={"__text","__stub_helper","__symbolstub1"},str(code))
    require(deps==list(LIBS)[:4 if gui else 1],"dependencies")
    a,num,strings,total=table
    for i in range(num):
        idx,t,section,desc,value=struct.unpack_from("<IBBHI",b,a+i*12)
        name=b[strings+idx:strings+total].split(b"\0")[0].decode()
        if t&14==0:
            ordinal=desc>>8
            require(1<=ordinal<=len(deps) and name in LIBS[deps[ordinal-1]],"import "+name)
            imports[name]=deps[ordinal-1]
        else:
            require(not desc&8,"Thumb symbol")
            symbols[name]=value
    expected={s for d in deps for s in LIBS[d]}-{"__objc_empty_vtable"}
    if gui: expected.remove("_puts")
    require(set(imports)==expected and symbols["_start"]==entry,"symbols")
    listing=instructions(b,sections,literals,base)
    subprocess.run([BIN/"machocheck.exe",path],check=True)
    info=subprocess.check_output([BIN/"dyldinfo.exe","-bind","-lazy_bind",path],text=True)
    binds={int(row[2],16):row[-1] for row in map(str.split,info.splitlines()) if row and row[0]=="__DATA"}
    require(set(binds.values())==set(imports),"dyld bindings")
    lines=[f"{path.name} MH_EXECUTE ARM 12 subtype 6 iOS 4.2.1 entry {entry:#x}",
           "commands "+" ".join(map(hex,commands)),sig,*deps,info,
           f"{len(listing)} A32 instructions",*(f"{a:08x} {s}" for a,s in listing.items())]
    (OUT/(path.name+".audit")).write_text("\n".join(lines)+"\n",encoding="utf-8")
    print(lines[0],sig,len(listing),"instructions")
    return base,entry,symbols,binds,listing

if __name__=="__main__":
    for path in (OUT/"hello",APP/"Mini"): audit(path)
