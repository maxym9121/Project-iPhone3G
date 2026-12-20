"""Windows x64, run from root. Install dependencies only under .local."""
from pathlib import Path
import hashlib
import shutil
import subprocess
import sys
import urllib.request
import zipfile

root=Path(".local")
root.mkdir(exist_ok=True)
def download(name,url,expected):
    path=root/name
    if not path.exists():
        with urllib.request.urlopen(url,timeout=120) as response, path.with_suffix(".part").open("wb") as f:
            shutil.copyfileobj(response,f)
        path.with_suffix(".part").replace(path)
    with path.open("rb") as f:
        digest=hashlib.file_digest(f,"sha256").hexdigest()
    if digest!=expected: raise ValueError(f"{path} SHA256 mismatch, inspect local file")
    return path

archive=download("apple.zip",
    "https://github.com/LongDirtyAnimAlf/fpcupdeluxe/releases/download/wincrossbins_v1.3/WinCrossBinsAppleAll.zip",
    "e725309b966223725f786ff7dfdf3a69828e0eb71f5b7a3fd45bfe7a647c1cfc")
download("ldid.exe",
    "https://github.com/ProcursusTeam/ldid/releases/download/v2.1.5-procursus8/ldid_w64_x86_64.exe",
    "731054927436b05090e59ea58dd369eb11fcc4aab460c0ba1ae0c3a86b7ca475")
with zipfile.ZipFile(archive) as z:
    for member in z.namelist():
        if Path(member).parent.as_posix()=="cross/bin/all-apple/bin" and member.endswith((".dll",".exe")):
            z.extract(member,root)
runtime=root/"runtime"
if not all((runtime/pkg).is_dir() for pkg in ("capstone-5.0.6.dist-info","unicorn-2.1.4.dist-info")):
    subprocess.run([sys.executable,"-m","pip","install","--only-binary=:all:","--target",str(runtime),
                    "--upgrade","capstone==5.0.6","unicorn==2.1.4"],check=True)
