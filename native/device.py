"""Explicit operations only. Never restore, pair, jailbreak or flash."""
import argparse
import json
from pathlib import Path
import ipaddress
import plistlib
import re
import shutil
import sys
import subprocess as sp

TARGET=("iPhone1,2","4.2.1","8C148")
PROJECTS=json.loads(Path("diagnostics/projects.json").read_text())
TRANSFER="""set -e
umask 077
p=$(mktemp /var/tmp/legacy.XXXXXX)
trap 'rm -f "$p"' EXIT
cat > "$p"
dpkg -i "$p"
"""


def check_target(info):
    if tuple(info.get(k) for k in ("ProductType","ProductVersion","BuildVersion"))!=TARGET:
        raise ValueError("expected iPhone1,2 / 4.2.1 / 8C148")


def usb(action,udid):
    if action=="list":return ["idevice_id","-l"]
    if not udid or not re.fullmatch("[a-fA-F0-9]{40}",udid):
        raise ValueError("specify one 40-hex USB UDID")
    return {"info":["ideviceinfo","-s","-u",udid,"-x"],
            "tunnel":["iproxy","-s","127.0.0.1","-u",udid,"2222:22"],
            "logs":["idevicesyslog","-u",udid],
            "crash":["idevicecrashreport","-u",udid,"-k","out/crashes"]}[action]


def ssh(host,port,user):
    ip=ipaddress.IPv4Address(host)
    if not (ip.is_loopback or ip in ipaddress.ip_network("192.168.0.0/16") or
            ip in ipaddress.ip_network("10.0.0.0/8") or ip in ipaddress.ip_network("172.16.0.0/12")):
        raise ValueError("require loopback or private LAN")
    if not 1<=port<=65535:raise ValueError("port")
    return ["ssh","-T","-o","StrictHostKeyChecking=yes","-o","BatchMode=yes",
            "-o","ConnectTimeout=10","-p",str(port),user+"@"+str(ip)]


def collect(prefix):
    api=json.loads(Path("compat/api.json").read_text())
    libs=" ".join(v[0] for v in api.values())
    query=("uname -a; df -k / /var; vm_stat || echo 'vm_stat unavailable'; "
           "for f in "+libs+"; do if test -r \"$f\"; then echo readable \"$f\"; "
           "else echo absent-or-cached \"$f\"; fi; done; ls /System/Library/Caches/com.apple.dyld/")
    sp.run(prefix+[query],check=True)


def remote(args):
    modify=args.action in ("install","remove")
    prefix=ssh(args.host,args.port,"root" if modify else "mobile")
    version=plistlib.loads(sp.check_output(prefix+["cat /System/Library/CoreServices/SystemVersion.plist"]))
    version["ProductType"]=sp.check_output(prefix+["sysctl -n hw.machine"]).decode().strip()
    check_target(version)
    if args.action=="status":return collect(prefix)
    name=args.name
    if name not in PROJECTS:raise ValueError("select diagnostic")
    if args.action=="run":
        if name=="UIKitTest":raise ValueError("launch via SpringBoard")
        return sp.run(prefix+["/usr/bin/"+name],check=True)
    if not args.apply:raise ValueError("explicit --apply required")
    if args.action=="remove":
        return sp.run(prefix+["dpkg -r local.legacy."+name.lower()],check=True)
    from legacy import Workspace
    w=Workspace(Path("diagnostics/projects.json"))
    data=w.package(name).read_bytes()
    target="/Applications/UIKitTest.app" if name=="UIKitTest" else "/usr/bin/"+name
    sp.run(prefix+[f"test ! -e {target} && test ! -L {target}"],check=True)
    return sp.run(prefix+[TRANSFER],input=data,check=True)


def apple_usb_ids(raw):
    # Do not log instance paths or USB serial numbers. A VID is not a model.
    return sorted(set(x.decode() for x in re.findall(
        rb"VID_05AC&PID_[0-9A-F]{4}",raw.replace(b"\0",b"").upper())))


def main():
    c=argparse.ArgumentParser()
    c.add_argument("action",choices="list info tunnel logs crash status install remove run".split())
    c.add_argument("--name",choices=PROJECTS)
    c.add_argument("--udid")
    c.add_argument("--host",default="127.0.0.1")
    c.add_argument("--port",default=2222,type=int)
    c.add_argument("--apply",action="store_true")
    args=c.parse_args()
    if args.action in ("status","install","remove","run"):
        remote(args)
        return
    cmd=usb(args.action,args.udid)
    if not shutil.which(cmd[0]):
        if args.action=="list" and sys.platform=="win32" and shutil.which("pnputil.exe"):
            raw=sp.check_output(["pnputil.exe","/enum-devices","/connected","/bus","USB","/deviceids"])
            print("PnP only, idevice_id missing. Apple USB product IDs:",apple_usb_ids(raw))
            return
        raise SystemExit(f"Missing {cmd[0]} on PATH. See DEVICE_TEST_PLAN.md")
    if args.action=="info":
        info=plistlib.loads(sp.check_output(cmd))
        print({k:info.get(k) for k in ("ProductType","BuildVersion","ProductVersion")})
        check_target(info)
    else:
        if args.action=="crash":Path("out/crashes").mkdir(exist_ok=True,parents=True)
        sp.run(cmd,check=True)

if __name__=="__main__":
    try:
        main()
    except FileNotFoundError as e:
        raise SystemExit(f"File or program unavailable: {e.filename}. See DEVICE_TEST_PLAN.md")
