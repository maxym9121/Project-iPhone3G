import io
import subprocess as sp
import tarfile
import unittest
from struct import pack,unpack
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3,
    UC_ARM_REG_LR,UC_ARM_REG_SP,UC_ARM_REG_PC,UC_ARM_REG_CPSR,UC_ARM_REG_FPEXC,UC_CPU_ARM_1176)
from legacy import Workspace,BIN
from image32 import Image,need
from isa import scan


def payload(b):
    need(b[:8]==b"!<arch>\n","ar")
    p=8
    for name in (b"debian-binary",b"control.tar.gz",b"data.tar.gz"):
        need(b[p:p+16].strip()==name and b[p+58:p+60]==b"`\n","member")
        n=int(b[p+48:p+58])
        data=b[p+60:p+60+n]
        p+=60+n+n%2
        if name==b"debian-binary": need(data==b"2.0\n","deb format")
        if name==b"control.tar.gz":
            with tarfile.open(fileobj=io.BytesIO(data),mode="r:gz") as t:
                need(t.getnames()==["./control"] and t.getmembers()[0].isfile(),"control")
    need(p==len(b),"trailer")
    with tarfile.open(fileobj=io.BytesIO(data),mode="r:gz") as t:
        result={}
        for m in t:
            need(m.name not in result and m.uid==m.gid==0 and (m.isfile() or m.isdir()),"entry")
            result[m.name]=(m.mode,t.extractfile(m).read() if m.isfile() else None)
        return result


def emulate(w,oom):
    app=w.dest("Calling")
    img=Image(app.read_bytes())
    dylib=Image(w.dest("Delta").read_bytes())
    u=Uc(UC_ARCH_ARM,UC_MODE_ARM)
    u.ctl_set_cpu_model(UC_CPU_ARM_1176)
    u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
    u.mem_map(0x1000,0x7f000)
    valid=set()
    for obj,slide in [(img,0),(dylib,0x20000)]:
        for addr,off,n,prot in obj.segs:
            if n:u.mem_write(addr+slide,obj.b[off:off+n])
        valid.update(a+slide for a in scan(obj))
    dest=dylib.syms["_delta"][0]+0x20000
    traps={}
    for line in sp.check_output([BIN/"dyldinfo.exe","-lazy_bind",app],text=True).splitlines():
        if not line.startswith("__DATA"):continue
        row=line.split()
        name=row[-1]
        target=dest if name=="_delta" else 0x40000+4*len(traps)
        if target!=dest:traps[target]=name
        u.mem_write(int(row[2],16),pack("<I",target))
    u.reg_write(UC_ARM_REG_SP,0x7f004)
    u.mem_write(0x7f004,pack("<III",1,0,0))
    events=[]
    exits=[]
    def hook(cpu,pc,size,_):
        a,b,c,d,sptr=[cpu.reg_read(x) for x in (UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3,UC_ARM_REG_SP)]
        need(size==4 and not cpu.reg_read(UC_ARM_REG_CPSR)&32 and sptr%4==0,"ARM state")
        if pc==img.syms["_pair"][0]:
            need((b,c,d)==(2,3,4) and unpack("<II",cpu.mem_read(sptr,8))==(10,3) and a%4==0,"hidden result pointer")
            events.append("sret")
        if pc==img.syms["_select_double"][0]:
            need((a,b,c,d)==(0,0,0x3ff80000,0) and unpack("<I",cpu.mem_read(sptr,4))[0]==0x40040000,"double")
            events.append("double")
        if pc==img.syms["_sum_vfp"][0]:
            need((a,b)==(0x3fa00000,0x40200000),"float")
            events.append("vfp")
        if pc==dest:events.append("dylib")
        if pc in valid:return
        fn=traps[pc]
        events.append(fn)
        if fn=="_exit":
            exits.append(a)
            cpu.emu_stop()
            return
        if fn=="_malloc":
            need(a==4,"allocation size")
            cpu.reg_write(UC_ARM_REG_R0,0 if oom else 0x50000)
        elif fn=="_free":need(a==0x50000,"free")
        else:raise ValueError(fn)
        cpu.reg_write(UC_ARM_REG_PC,cpu.reg_read(UC_ARM_REG_LR))
    u.hook_add(UC_HOOK_CODE,hook)
    u.emu_start(img.entry,0,count=2000)
    need(exits==[7 if oom else 0],"exit "+str(exits))
    need(events==(["_malloc","_exit"] if oom else ["_malloc","sret","dylib","double","vfp","_free","_exit"]),str(events))


class Platform(unittest.TestCase):
    def test_cycle(self):
        w=Workspace(Path("probes/projects.json"))
        w.projects["Delta"]["deps"]=["Delta"]
        with self.assertRaises(ValueError):list(w.order("Delta"))


def probe(config,oom):
    def case(self):
        w=Workspace(Path("probes/projects.json"),config)
        w.verify("Arithmetic")
        w.verify("Delta")
        w.verify("Calling")
        files=payload(w.package("Calling").read_bytes())
        self.assertEqual(set(files),{"./usr/lib/libDelta.dylib","./usr/bin/Calling"})
        emulate(w,oom)
    return case


def guest(path):
    """Map a linked A32 executable directly; no iOS or imports."""
    img=Image(path.read_bytes())
    u=Uc(UC_ARCH_ARM,UC_MODE_ARM)
    u.ctl_set_cpu_model(UC_CPU_ARM_1176)
    for (addr,size),(_,off,length,prot) in zip(img.vm,img.segs):
        if not prot or not size:continue
        need(addr%4096==0,"unaligned segment")
        u.mem_map(addr,(size+4095)&~4095)
        if length:u.mem_write(addr,img.b[off:off+length])
    u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
    stack=0x7000000
    end=stack+0xf000
    u.mem_map(stack,0x10000)
    return img,u,end


def run_diagnose(path,count=5000000):
    img,u,end=guest(path)
    u.reg_write(UC_ARM_REG_SP,end)
    u.reg_write(UC_ARM_REG_LR,end)
    u.emu_start(img.syms["_diagnose"][0],end,timeout=max(5000000,count//2),count=count)
    need(u.reg_read(UC_ARM_REG_PC)==end and u.reg_read(UC_ARM_REG_SP)==end,"diagnostic did not return cleanly")
    return u.reg_read(UC_ARM_REG_R0)


def diagnostic(name):
    def case(self):
        for config in ("debug","release"):
            with self.subTest(config=config):
                w=Workspace(Path("diagnostics/projects.json"),config)
                p=w.dest(name)
                prev=(w.out/(name+".deb")).read_bytes()
                self.assertEqual(prev,w.package(name).read_bytes())
                files=payload(prev)
                if name=="UIKitTest":
                    self.assertIn("TestDelegate",Image(p.read_bytes()).classes())
                    self.assertEqual(files,{"./Applications/UIKitTest.app":(0o755,None),
                        "./Applications/UIKitTest.app/Info.plist":(0o644,w.plist(name)),
                        "./Applications/UIKitTest.app/UIKitTest":(0o755,p.read_bytes())})
                else:
                    expected={"./usr/bin/"+name:(0o755,p.read_bytes())}
                    if notice:=w.projects[name].get("copyright"):
                        doc=f"./usr/share/doc/local.legacy.{name.lower()}/copyright"
                        expected[doc]=(0o644,(w.root/notice).read_bytes())
                    self.assertEqual(files,expected)
                    if name in ("TLSFTest","MemoryStringTest","DSPTest","AllocProbeTest","LZ4Test","StreamTest","CryptoTest","JpegTest"):
                        # -O0 LZ4 over the whole size/pattern matrix needs a
                        # much larger instruction budget than the default 5M.
                        self.assertEqual(run_diagnose(p,{"LZ4Test":48000000,"StreamTest":64000000,"CryptoTest":100000000,"JpegTest":150000000,"MemoryStringTest":28000000,"DSPTest":20000000}.get(name,5000000)),0)
    return case


for config in ("debug","release"):
    for oom in (False,True):
        setattr(Platform,f"test_{config}_oom_{oom}",probe(config,oom))
for name in Workspace(Path("diagnostics/projects.json")).projects:
    setattr(Platform,"test_"+name,diagnostic(name))

if __name__=="__main__":unittest.main()
