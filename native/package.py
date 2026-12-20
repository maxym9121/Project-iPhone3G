"""Deterministic gzip/ustar package for legacy dpkg, no maintainer scripts."""
from pathlib import Path
import gzip
import io
import tarfile
import zipfile
import hashlib
from build import APP, OUT

DIST=Path("release")
DEB=DIST/"legacy-mini_1.1-1_iphoneos-arm.deb"
ZIP=DIST/"Mini.zip"
CONTROL=b"""Package: local.legacy.mini
Version: 1.1-1
Architecture: iphoneos-arm
Maintainer: Project-iPhone3G <noreply@localhost>
Section: Utilities
Name: Mini ARMv6
Description: Minimal iPhone 3G UIKit and console launch probes.
"""
def archive(files):
    stream=io.BytesIO()
    with tarfile.open(fileobj=stream,mode="w",format=tarfile.USTAR_FORMAT) as tar:
        for name,(mode,data) in files.items():
            item=tarfile.TarInfo(name)
            item.mode=mode
            item.uname=item.gname="root"
            if data is None: item.type=tarfile.DIRTYPE
            else: item.size=len(data)
            tar.addfile(item,None if data is None else io.BytesIO(data))
    return gzip.compress(stream.getvalue(),mtime=0,compresslevel=9)

def package():
    DIST.mkdir(exist_ok=True)
    files={"./Applications/Mini.app/":(0o755,None),
           "./Applications/Mini.app/Mini":(0o755,(APP/"Mini").read_bytes()),
           "./Applications/Mini.app/Info.plist":(0o644,(APP/"Info.plist").read_bytes()),
           "./usr/bin/legacy-hello":(0o755,(OUT/"hello").read_bytes())}
    with DEB.open("wb") as f:
        f.write(b"!<arch>\n")
        for name,data in [("debian-binary",b"2.0\n"),
                          ("control.tar.gz",archive({"./control":(0o644,CONTROL)})),
                          ("data.tar.gz",archive(files))]:
            f.write(f"{name:<16}{0:<12}{0:<6}{0:<6}{'100644':<8}{len(data):<10}`\n".encode())
            f.write(data)
            if len(data)%2:f.write(b"\n")
    with zipfile.ZipFile(ZIP,"w") as z:
        for name,(mode,data) in files.items():
            if data is None:continue
            item=zipfile.ZipInfo(name.removeprefix("./Applications/") if "Mini.app" in name else "hello")
            item.create_system=3
            item.external_attr=(0o100000|mode)<<16
            z.writestr(item,data)
    for name in ("Mini.audit","hello.audit"):
        (DIST/name).write_bytes((OUT/name).read_bytes().replace(b"\r\n",b"\n"))
    (DIST/"SHA256SUMS").write_bytes("".join(
        f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in (ZIP,DEB)).encode())
