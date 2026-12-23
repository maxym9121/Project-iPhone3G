"""Offline suite once native/setup.py has installed the pinned tools."""
from pathlib import Path
import os
import subprocess
import sys
import hashlib
import shutil
from concurrent.futures import ThreadPoolExecutor

os.environ["PYTHONPATH"]=str(Path(".local/runtime").resolve())

def run(script,*args):
    subprocess.run([sys.executable,"native/"+script+".py",*args],check=True)

def build(config):
    for folder in ("diagnostics","probes"):
        run("legacy","all","*","--file",folder+"/projects.json","--config",config)
    return {f:hashlib.sha256(f.read_bytes()).hexdigest() for folder in ("diagnostics","probes")
            for f in (Path("out/platform")/config/folder).glob("*.deb")}

if __name__=="__main__":
    if sys.platform == "win32" and shutil.which("gcc"):
        os.environ.setdefault("FAST_METER", "1")
    run("verify")
    run("tests_image")
    for config in ("release","debug"):
        a=build(config)
        b=build(config)
        if not a or a!=b:
            raise ValueError(f"{config} changed: {set(a.items())^set(b.items())}")
        print(config,len(a),"repeatable packages")
    run("tests_platform")
    run("tests_meter")
    # Each worker owns a separate output tree. Keep standard platform
    # consumers serial because they also rebuild shared link stubs.
    with ThreadPoolExecutor(max_workers=3) as pool:
        jobs = [pool.submit(run, "tests_"+name) for name in
                ("memstr", "opt_matrix", "crypto", "dsp", "memstr_opt", "lz4_hot", "lz4_j5")]
        for name in ("alloc", "lz4", "stream", "jpeg"):
            run("tests_"+name)
        for job in jobs:
            job.result()
    run("tests_device")
    run("tests_loader")
