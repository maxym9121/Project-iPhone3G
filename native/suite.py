"""Offline suite once native/setup.py has installed the pinned tools."""
from pathlib import Path
import os
import subprocess
import sys
import hashlib

os.environ["PYTHONPATH"]=str(Path(".local/runtime").resolve())

def run(script,*args):
    subprocess.run([sys.executable,"native/"+script+".py",*args],check=True)

def build(config):
    for folder in ("diagnostics","probes"):
        run("legacy","all","*","--file",folder+"/projects.json","--config",config)
    return {f:hashlib.sha256(f.read_bytes()).hexdigest() for folder in ("diagnostics","probes")
            for f in (Path("out/platform")/config/folder).glob("*.deb")}

if __name__=="__main__":
    run("verify")
    run("tests_image")
    for config in ("release","debug"):
        a=build(config)
        b=build(config)
        if not a or a!=b:
            raise ValueError(f"{config} changed: {set(a.items())^set(b.items())}")
        print(config,len(a),"repeatable packages")
    run("tests_platform")
    run("tests_memstr")
    run("tests_memstr_opt")
    run("tests_opt_matrix")
    run("tests_dsp")
    run("tests_alloc")
    run("tests_lz4")
    run("tests_stream")
    run("tests_crypto")
    run("tests_device")
    run("tests_loader")
