"""Run linked A32 code with simulated imports. No iOS or dyld emulation."""
from struct import pack, unpack
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm_const import (UC_CPU_ARM_1176, UC_ARM_REG_R0, UC_ARM_REG_R1,
    UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC,
    UC_ARM_REG_CPSR)
from audit import audit, require, OUT, APP


def smoke(path):
    base,entry,symbols,binds,listing=audit(path)
    cpu=Uc(UC_ARCH_ARM,UC_MODE_ARM)
    cpu.ctl_set_cpu_model(UC_CPU_ARM_1176)
    cpu.mem_map(base,0x10000)
    cpu.mem_write(base,path.read_bytes())
    cpu.mem_map(0x20000,0x20000)
    traps={}
    for i,(address,name) in enumerate(binds.items()):
        slot=0x20000+i*4
        traps[slot]=name
        cpu.mem_write(address,pack("<I",slot))
    cpu.reg_write(UC_ARM_REG_SP,0x3f000)
    cpu.mem_write(0x3f000,pack("<III",1,0x3f010,0)+b"\0"*4+b"Mini\0")
    events=[]
    visited=set()
    def string(ptr):
        return bytes(cpu.mem_read(ptr,80)).split(b"\0")[0].decode()
    def hook(u,pc,size,ctx):
        require(size==4 and not u.reg_read(UC_ARM_REG_CPSR)&32,"non-A32")
        if pc in listing:
            visited.add(pc)
            return
        fn=traps[pc]
        a,b,c,d=map(u.reg_read,(UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3))
        result=0
        if fn=="_exit":
            require(a==0,"exit status")
            events.append("exit")
            u.emu_stop()
            return
        if fn=="_puts":
            events.append(string(a))
        elif fn=="_objc_msgSend":
            sel=string(b)
            events.append(sel)
            result=a
            if sel=="stringWithUTF8String:": result=c
            if sel=="setText:": events.append(string(c))
            if sel=="initWithFrame:":
                require(c==d==0 and unpack("<ff",u.mem_read(u.reg_read(UC_ARM_REG_SP),8))==(320,480),"frame")
        elif fn=="_UIApplicationMain":
            require(a==1 and string(d)=="MiniDelegate","delegate")
            events.append("UIApplicationMain")
        else: raise ValueError(fn)
        u.reg_write(UC_ARM_REG_R0,result)
        u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
    cpu.hook_add(UC_HOOK_CODE,hook)
    cpu.emu_start(entry,0,count=1000)
    require(events[-1:]==["exit"],"no exit")
    if path.name=="Mini":
        require("UIApplicationMain" in events,"missing main")
        # Invoke the delegate separately, as UIKit itself is absent.
        cpu.reg_write(UC_ARM_REG_LR,0x2f000)
        cpu.emu_start(symbols["-[MiniDelegate applicationDidFinishLaunching:]"],0x2f000,count=1000)
        require(events[-1]=="makeKeyAndVisible" and "addSubview:" in events,"UI calls")
    require("Hello, iPhone 3G!" in events,"message")
    print("ARM1176 mock:",len(visited),"distinct instructions",events)

if __name__=="__main__":
    for path in (OUT/"hello",APP/"Mini"): smoke(path)
