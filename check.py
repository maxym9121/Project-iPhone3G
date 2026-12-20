import struct, sys
from pathlib import Path

allowed = {"/usr/lib/libSystem.B.dylib", "/usr/lib/libobjc.A.dylib"} | {
    f"/System/Library/Frameworks/{x}.framework/{x}" for x in
    ("UIKit","Foundation","CoreGraphics","QuartzCore","Security","CoreFoundation","CFNetwork")}

def check(data, signed=False):
    magic,cpu,sub,kind,count,size,flags = struct.unpack_from("<7I",data)
    if (magic,cpu,sub,kind)!=(0xfeedface,12,6,2):
        raise ValueError("need thin ARMv6 executable")
    pos,end=28,28+size
    deps=set()
    seen=set()
    if end>len(data): raise ValueError("truncated")
    for _ in range(count):
        cmd,n=struct.unpack_from("<II",data,pos)
        if n<8 or n%4 or pos+n>end: raise ValueError("command size")
        block=data[pos:pos+n]
        seen.add(cmd)
        if cmd==12:
            off=struct.unpack_from("<I",block,8)[0]
            if off<24 or b"\0" not in block[off:]: raise ValueError("bad dylib")
            dep=block[off:].split(b"\0")[0].decode()
            if dep not in allowed: raise ValueError(dep)
            deps.add(dep)
        elif cmd==0x25:
            if struct.unpack_from("<I",block,8)[0]>0x40201: raise ValueError("minimum iOS")
        elif cmd==0x1d:
            offset,length=struct.unpack_from("<II",block,8)
            if length<12 or offset+length>len(data) or data[offset:offset+4]!=bytes.fromhex("fade0cc0"):
                raise ValueError("invalid signature container")
        elif cmd not in {1,2,5,11,14,0x1b,0x1e,0x21,0x22,0x80000022,0x26,0x29}:
            raise ValueError(f"unapproved load command {cmd:#x}")
        pos+=n
    if pos!=end or not {1,5,14,0x25}<=seen or not deps or (signed and 29 not in seen):
        raise ValueError("missing required commands")
    return sorted(deps)

if __name__=="__main__":
    for p in sys.argv[1:]: print(p,check(Path(p).read_bytes(),True))
