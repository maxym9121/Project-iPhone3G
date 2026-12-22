"""Inventory a readable system tree or dyld_v1 cache, without writing to it."""
from pathlib import Path
import argparse
import hashlib
import json
import plistlib
import struct
import zipfile
from image32 import cache_index, Image, need

SHA="98e5969c3baed660c9a26e94cd7ed4b3cdb7175900f448bcc2223bf885835ce0"


def inspect_ipsw(file):
    with file.open("rb") as stream:
        need(hashlib.file_digest(stream,"sha256").hexdigest()==SHA,"IPSW digest")
    with zipfile.ZipFile(file) as z:
        need(z.testzip() is None,"ZIP CRC")
        restore=plistlib.loads(z.read("Restore.plist"))
        build=plistlib.loads(z.read("BuildManifest.plist"))
        need(restore["ProductType"]=="iPhone1,2" and restore["ProductVersion"]=="4.2.1"
             and restore["ProductBuildVersion"]==build["ProductBuildVersion"]=="8C148","wrong platform")
        dmg=restore["SystemRestoreImages"]["User"]
        with z.open(dmg) as stream:
            header=stream.read(12)
        return dict(product=restore["ProductType"],build=build["ProductBuildVersion"],version=restore["ProductVersion"],
                    sha256=SHA,root=dmg,size=z.getinfo(dmg).file_size,format=header.hex(),
                    encrypted=header.startswith(b"encrcdsa"),entries=len(z.infolist()))


def inventory(source):
    errors={}
    items={}
    def add(key,b,offset=0,cache=False):
        try:
            image=Image(b,offset,cache=cache)
            if image.kind not in (6,7,8):return
            items[key]=dict(exports=sorted(image.exports),dependencies=image.deps,
                            install=image.install,commands=list(map(hex,image.commands)),
                            truncated=image.truncated)
        except (ValueError,struct.error,IndexError) as err:
            errors[key]=str(err)
    if source.is_file():
        buf=source.read_bytes()
        for key,offset in cache_index(buf).items(): add(key,buf,offset,cache=True)
    else:
        need(source.is_dir(),"missing input")
        for path in source.rglob("*"):
            if not path.is_file() or not path.resolve().is_relative_to(source.resolve()):continue
            with path.open("rb") as f:
                if f.read(4) not in (bytes.fromhex("cefaedfe"),bytes.fromhex("cafebabe")):continue
            add("/"+path.relative_to(source).as_posix(),path.read_bytes())
    return dict(images=items,errors=errors)


def match(path,images):
    image=Image(path.read_bytes())
    def state(sym,dep):
        if dep not in images: return "unavailable"
        if images[dep].get("truncated"): return "unknown (truncated linkedit)"
        return "export" if sym in images[dep]["exports"] else "not found"
    return {s:state(s,d) for s,d in image.imports.items()}


if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("source",type=Path)
    cli.add_argument("--imports",nargs="*",type=Path)
    cli.add_argument("--built",action="store_true",help="compare release probes and Stage 1.1")
    args=cli.parse_args()
    if args.source.suffix.lower()==".ipsw":result=inspect_ipsw(args.source)
    else:
        result=inventory(args.source)
        paths=args.imports or []
        if args.built:
            paths.extend([Path("out/native/hello"),Path("out/native/Mini.app/Mini")])
            for group in ("diagnostics","probes","loader"):
                manifest=json.loads(Path(group,"projects.json").read_text())
                for name,p in manifest.items():
                    base=Path("out/platform/release",group,name)
                    if p["kind"]=="app":paths.append(base/(name+".app")/name)
                    if p["kind"]=="console":paths.append(base/name)
                    if p["kind"]=="dynamic":paths.append(base/("lib"+name+".dylib"))
        result["matches"]={str(p):match(p,result["images"]) for p in paths}
    print(json.dumps(result,indent=2))
