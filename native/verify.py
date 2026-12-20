"""Build twice, execute target smoke tests, reject mutations, unpack artifacts."""
import io
import tarfile
import zipfile
from build import build,OUT,APP
from package import package,DEB,ZIP
from audit import audit,require,instructions
from smoke import smoke


def reject(fn,*args):
    try: fn(*args)
    except ValueError:return
    raise AssertionError("invalid input accepted")


def test():
    previous=None
    for _ in range(2):
        build()
        for path in (OUT/"hello",APP/"Mini"): smoke(path)
        package()
        current=(ZIP.read_bytes(),DEB.read_bytes())
        if previous:require(current==previous,"nondeterministic output")
        previous=current
    src=(OUT/"hello").read_bytes()
    bad=OUT/"bad"
    for pos in (8,src.index(b"Hello,")):
        data=bytearray(src)
        data[pos]^=15
        bad.write_bytes(data)
        reject(audit,bad)
    bad.unlink()
    # Synthetic ARMv7 MOVW, NEON and Thumb-2 encodings.
    for raw in ("010000e3","500100f2","40f20000"):
        reject(instructions,bytes.fromhex(raw)+bytes(36),
               {"__text":(0,4,0),"__stub_helper":(4,36,4)},[],0)
    with zipfile.ZipFile(ZIP) as z:
        require(z.testzip() is None and z.read("hello")==src,"zip")
        require(z.read("Mini.app/Mini")== (APP/"Mini").read_bytes(),"app")
    with DEB.open("rb") as f:
        require(f.read(8)==b"!<arch>\n","ar")
        for name in ("debian-binary","control.tar.gz","data.tar.gz"):
            h=f.read(60)
            require(h[:16].strip()==name.encode() and h[-2:]==b"`\n","ar header")
            n=int(h[48:58]);data=f.read(n);f.read(n%2)
            if name=="debian-binary":
                require(data==b"2.0\n","version")
                continue
            with tarfile.open(fileobj=io.BytesIO(data),mode="r:gz") as t:
                if name.startswith("control"):
                    require(b"Architecture: iphoneos-arm\n" in t.extractfile("./control").read(),"arch")
                else:
                    require(len(t.getmembers())==4,"unexpected payload")
                    for entry,path in [("./usr/bin/legacy-hello",OUT/"hello"),("./Applications/Mini.app/Mini",APP/"Mini")]:
                        require(t.getmember(entry).mode==0o755 and t.extractfile(entry).read()==path.read_bytes(),"payload")
        require(f.read()==b"","trailing bytes")
    print("PASS: reproducible .deb and .zip, payloads, mutations, audit and target smoke tests")

if __name__=="__main__":test()
