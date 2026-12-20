"""Standalone assembler smoke test with rustc 1.100, no Apple SDK."""
import os, json, subprocess, pathlib, struct
os.environ.update(RUSTC_BOOTSTRAP="1", IPHONEOS_DEPLOYMENT_TARGET="4.2")
out = pathlib.Path("out")
out.mkdir(exist_ok=True)
rust = ["rustc", "-Z", "unstable-options"]
spec = json.loads(subprocess.check_output(rust+["--print","target-spec-json","--target","armv7s-apple-ios"]))
spec.pop("metadata")
spec.update(cpu="arm1176jzf-s",features="+v6,+vfp2,-neon", **{"llvm-target":"armv6-apple-ios","llvm-floatabi":"hard","max-atomic-width":32})
(out/"phone.json").write_text(json.dumps(spec))
subprocess.run(rust+["--target","out/phone.json","--emit=obj","--crate-type=lib","probe.rs","-o","out/probe.o"],check=True)
raw=(out/"probe.o").read_bytes()
print(struct.unpack_from("<7I",raw))
if struct.unpack_from("<4I",raw)!=(0xfeedface,12,6,1) or bytes.fromhex("1eff2fe1") not in raw:
    raise ValueError("unexpected architecture or missing bx lr")

