"""Check the staged tree, including exact hashes of the only binary releases."""
import hashlib
from pathlib import Path
import re
import subprocess as sp
import sys
import unittest

RELEASE={
    "release/Mini.zip":"b0ee96dd003141f35f3b1a5645481d6b462ecba72de1bba6371364e969388d10",
    "release/legacy-mini_1.1-1_iphoneos-arm.deb":"7208c55e9cead2a762d92a052bed6b097df1abdf6fd02cf28d27e44cfbbb3402",
}
EXT=set(".audit .c .cpp .cc .h .html .json .m .md .mm .ps1 .py .rs .s .sh .txt .yml .yaml".split())
SECRET=re.compile(rb"-----BEGIN (?:[A-Z0-9 ]+ )?PRIVATE KEY-----|gh[pousr]_[a-zA-Z0-9]{32,}|github_pat_[A-Za-z0-9_]{40,}|AKIA[A-Z0-9]{16}|(?i:(?:password|api_key|access_token)\s*[:=]\s*['\x22][^'\x22\n]{8,})")


def validate(name,data):
    if name in RELEASE:
        if hashlib.sha256(data).hexdigest()!=RELEASE[name]: raise ValueError("unreviewed release")
        return
    if name not in (".gitignore",".gitattributes","release/SHA256SUMS","research/vendor/jpeg/IJG-README","research/vendor/jpeg/jconfig.cfg","research/vendor/jpeg/LICENSE","research/vendor/tlsf/LICENSE","research/vendor/lz4/LICENSE","research/vendor/openssl-arm/LICENSE") and Path(name).suffix.lower() not in EXT:
        raise ValueError("unexpected file type")
    if re.search(r"(?i)(\.sdk/|\.framework/|(^|/)(\.local|out|\.env|private|firmware|rootfs|dyld_shared_cache[^/]*)($|[./]))",name):
        raise ValueError("private path")
    data.decode("utf8")
    if b"\0" in data or SECRET.search(data):raise ValueError("binary or credential")


def check():
    paths=sp.check_output(["git","ls-files","-s","-z"]).split(b"\0")
    for record in filter(None,paths):
        info,path=record.split(b"\t",1)
        mode,oid,stage=info.split()
        name=path.decode()
        if mode not in (b"100644",b"100755") or stage!=b"0": raise ValueError(name)
        try:validate(name,sp.check_output(["git","cat-file","blob",oid.decode()]))
        except ValueError as ex:raise ValueError("blocked: "+name) from ex
    print("Index checked:",len(paths)-1)


class Guard(unittest.TestCase):
    def test_denied(self):
        for name,data in [("iPhoneOS4.2.sdk/a.h",b"x"),("f.ipsw",b"x"),("lib.dylib",b"x"),
                          ("release/Mini.zip",b"x"),("a.py",b"ghp_"+b"x"*36),
                          ("b.md",b"-----BEGIN "+b"PRIVATE KEY-----")]:
            self.assertRaises(ValueError,validate,name,data)

if __name__=="__main__":
    check()
    unittest.main()
