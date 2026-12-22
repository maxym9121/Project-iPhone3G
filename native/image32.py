"""Read-only, bounded inspection of little-endian 32-bit Darwin ARM images."""
import argparse
import json
from pathlib import Path
import struct
from struct import unpack_from


def need(test, what):
    if not test:
        raise ValueError(what)


def string(buf, off, end=None):
    stop = buf.find(b"\0", off, min(end or len(buf), off+8192))
    need(0 <= off <= stop, "unterminated string")
    return buf[off:stop].decode("utf8", "replace")


def slice6(b):
    if b[:4] == b"\xca\xfe\xba\xbe":
        count, = unpack_from(">I", b, 4)
        need(count <= 128, "fat count")
        for i in range(count):
            cpu, sub, off, n, align = unpack_from(">5I", b, 8+i*20)
            if (cpu, sub) == (12, 6):
                need(off+n <= len(b) and align <= 31 and not off % (1 << align), "fat slice")
                return b[off:off+n]
        raise ValueError("no armv6 slice")
    return b


def trie(data):
    def number(pos):
        result = 0
        for shift in range(0, 64, 7):
            need(pos < len(data), "truncated ULEB")
            v = data[pos]
            pos += 1
            result |= (v & 127) << shift
            if v < 128:
                return result, pos
        raise ValueError("ULEB overflow")
    pending, visited, names = [(0,"")], set(), set()
    while pending:
        p, prefix = pending.pop()
        need(p not in visited and len(prefix)<8192, "export cycle")
        visited.add(p)
        n, p = number(p)
        if n:
            names.add(prefix)
        p += n
        need(p < len(data), "export node")
        count = data[p]
        p += 1
        for _ in range(count):
            edge = string(data,p)
            p = data.index(b"\0",p)+1
            child,p = number(p)
            pending.append((child,prefix+edge))
    return names


class Image:
    def __init__(self, data, header=0, cache=False):
        """cache=True: the image lives inside a dyld_v1 cache file. The
        8C148 restore cache truncates some images' __LINKEDIT at the end
        of the file, so segment sizes are clamped to the bytes actually
        present instead of failing."""
        self.b = b = slice6(data)
        magic,cpu,sub,self.kind,count,total,self.flags = unpack_from("<7I", b, header)
        need((magic,cpu,sub)==(0xfeedface,12,6), "expected thin ARMv6")
        self.deps, self.commands, self.segs = [], [], []
        self.sections,self.syms,self.imports,self.exports = {},{},{},set()
        self.install = None
        self.vm=[]
        self.entry = self.target = self.signature = None
        self.literals = []
        self.truncated = False  # cache mode: linkedit cut at end of file
        p = header+28
        end = p+total
        need(count<=4096 and end<=len(b), "header size")
        table = exports = None
        for _ in range(count):
            cmd,n = unpack_from("<II",b,p)
            need(n>=8 and n%4==0 and p+n<=end, "load command")
            self.commands.append(cmd)
            c = b[p:p+n]
            if cmd==1:
                va,vs,off,sz,_,prot,num = unpack_from("<7I",c,24)
                need(n==56+68*num, "segment range")
                if cache and off+sz>len(b):
                    sz = max(0, len(b)-off)
                    self.truncated = True
                need(off+sz<=len(b), "segment range")
                self.vm.append((va,vs))
                self.segs.append((va,off,sz,prot))
                for i in range(num):
                    name,seg,a,l,o,_,_,_,flags = unpack_from("<16s16s7I",c,56+68*i)
                    key=name.rstrip(b"\0").decode()
                    if key in self.sections:
                        key=seg.rstrip(b"\0").decode()+":"+key
                    self.sections[key]=(a,l,o,flags)
            elif cmd in (12,13,0x80000018,0x8000001f,0x80000023):
                name=string(c,unpack_from("<I",c,8)[0])
                if cmd==13: self.install=name
                else: self.deps.append(name)
            elif cmd==2: table=unpack_from("<4I",c,8)
            elif cmd in (34,0x80000022): exports=unpack_from("<II",c,40)
            elif cmd==37: self.target=unpack_from("<I",c,8)[0]
            elif cmd==29: self.signature=unpack_from("<II",c,8)
            elif cmd==5:
                need(unpack_from("<II",c,8)==(1,17),"thread flavor")
                self.entry,psr=unpack_from("<II",c,76)
                need(not psr&32, "Thumb entry")
            elif cmd==41:
                a,z=unpack_from("<II",c,8)
                need(z%8==0 and a+z<=len(b),"data in code")
                self.literals=[unpack_from("<IHH",b,i) for i in range(a,a+z,8)]
            p+=n
        need(p==end,"command count")
        if table:
            a,num,st,length=table
            if not cache:
                need(a+12*num<=len(b) and st+length<=len(b),"symbol table")
            for i in range(num):
                if a+i*12+12>len(b): break
                idx,t,sect,d,val=unpack_from("<IBBHI",b,a+i*12)
                if t&224: continue
                stop=b.find(b"\0",st+idx,min(len(b),st+length))
                if stop<=st+idx:
                    if cache:
                        self.truncated = True
                        break
                    raise ValueError("unterminated symbol name")
                name=b[st+idx:stop].decode("utf8","replace")
                self.syms[name]=(val,d,t)
                if t&1 and not t&14:
                    ordinal=d>>8
                    self.imports[name]=self.deps[ordinal-1] if 1<=ordinal<=len(self.deps) else None
                elif t&1 and not t&16: self.exports.add(name)
        if exports and exports[1]:
            a,n=exports
            if cache and a+n>len(b):
                n=max(0,len(b)-a)
            need(a+n<=len(b),"exports range")
            if n:
                if cache:
                    # A truncated trie can be garbage; keep the symtab
                    # exports instead of failing the whole image.
                    try:
                        self.exports=trie(b[a:a+n])
                    except (ValueError,struct.error,IndexError):
                        pass
                else:
                    self.exports=trie(b[a:a+n])

    def offset(self,ptr):
        for addr,off,n,_ in self.segs:
            if addr<=ptr<addr+n: return off+ptr-addr
        raise ValueError(f"unmapped address {ptr:#x}")

    def classes(self):
        def read(a): return unpack_from("<I",self.b,self.offset(a))[0]
        def text(a): return string(self.b,self.offset(a))
        va,n,*_=self.sections.get("__objc_classlist",(0,0))
        result={}
        need(n%4==0 and n<=400000,"class list")
        for a in range(va,va+n,4):
            cls=read(a)
            ro=read(cls+16)&~3
            name=text(read(ro+16))
            methods=read(ro+20)
            result[name]={}
            if methods:
                stride,count=read(methods)&~3,read(methods+4)
                need(stride==12 and count<65536,"unsupported method list")
                for i in range(count):
                    m=methods+8+i*stride
                    result[name][text(read(m))]=(text(read(m+4)),read(m+8))
        return result

    def summary(self):
        return dict(cpu="armv6",kind=self.kind,target=self.target,entry=self.entry,
                    commands=[hex(x) for x in self.commands],dependencies=self.deps,
                    imports=self.imports,exports=sorted(self.exports),classes=self.classes())


def cache_index(b):
    """Map install name -> file offset for every valid image entry.

    The 8C148 restore cache ships entries left over from earlier cache
    builds: their pathFileOffset no longer points at a NUL-terminated
    '/...' path and their address no longer holds an image (124 of 360
    are valid there). Stale entries are skipped, never raised; the
    caller sees only images that actually exist in the file."""
    need(b[:16].startswith(b"dyld_v1") and b"armv6" in b[:16],"legacy armv6 cache")
    mo,mc,io,ic=unpack_from("<4I",b,16)
    need(mc<=128 and ic<=100000 and io+32*ic<=len(b),"cache header")
    maps=[unpack_from("<QQQII",b,mo+32*i) for i in range(mc)]
    out={}
    for i in range(ic):
        va,_,_,s,_=unpack_from("<QQQII",b,io+32*i)
        stop=b.find(b"\0",s,min(len(b),s+1024))
        if stop<=s or not b[s:stop].startswith(b"/"):continue
        path=b[s:stop].decode("utf8","replace")
        for start,size,off,_,_ in maps:
            if start<=va<start+size:
                out[path]=off+va-start
                break
    return out


def compare(image,root):
    state={}
    root=root.resolve()
    for dep in set(image.imports.values()):
        if not dep or not dep.startswith("/"): continue
        file=(root/dep.lstrip("/")).resolve()
        need(file.is_relative_to(root),"dependency outside root")
        if file.is_file():
            state[dep]=Image(file.read_bytes()).exports
    return {s:("unavailable" if d not in state else "export" if s in state[d] else "not found")
            for s,d in image.imports.items()}


if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("file",type=Path)
    cli.add_argument("--root",type=Path)
    cli.add_argument("--image",help="install name in an old dyld cache")
    args=cli.parse_args()
    buf=args.file.read_bytes()
    if buf.startswith(b"dyld_v1") and not args.image:
        result=cache_index(buf)
    else:
        obj=Image(buf,cache_index(buf)[args.image] if args.image else 0,cache=bool(args.image))
        result=compare(obj,args.root) if args.root else obj.summary()
    print(json.dumps(result,indent=2))
