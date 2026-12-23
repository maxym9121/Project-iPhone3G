"""Stage 1.2j. Re-run the guest probes, retain their units and pair like workloads."""
import argparse
import importlib
import json
import os
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "out/research"
sys.path.insert(0, str(ROOT / ".local/runtime"))
sys.path.append(str(ROOT / "research"))
from report import write_report


def generate():
    if sys.platform == "win32" and shutil.which("gcc"):
        os.environ.setdefault("FAST_METER", "1")
    for module in ("alloc", "memstr", "dsp", "lz4", "stream", "crypto", "jpeg", "lz4_hot"):
        importlib.import_module("tests_"+module).report()


def load():
    raw = {}
    for key in ("alloc_guest", "alloc_frag", "dsp", "lz4_guest", "stream_guest",
                "crypto_guest", "jpeg_guest", "lz4_hot"):
        data = json.loads((OUT / (key+".json")).read_text())
        if data["platform"] != "unicorn_arm1176_not_iphone":
            raise ValueError(key)
        raw[key] = data["results"]
    mem = json.loads((ROOT / "out/exp/j4_mem/memopt_report.json").read_text())
    raw.update(memory=mem["rows"], division=mem["division"])
    for key, n in {"memory":686, "division":8, "lz4_hot":280, "crypto_guest":55,
                   "jpeg_guest":29, "dsp":712, "lz4_guest":20, "stream_guest":11}.items():
        if len(raw[key]) != n:
            raise ValueError(f"{key}: incomplete matrix")
    return raw


def pairs(raw):
    rows = []

    def pair(group, case, before, after, a, b):
        def traffic(x):
            if "data_bytes" in x:
                return x["data_bytes"]
            if "data_read_bytes" in x:
                return x["data_read_bytes"]+x["data_written_bytes"]
            return None
        rows.append(dict(group=group, case=case, baseline=before, candidate=after,
                         hooks_before=a["code_hooks"], hooks_after=b["code_hooks"],
                         bytes_before=traffic(a), bytes_after=traffic(b),
                         compressed_before=a.get("compressed"), compressed_after=b.get("compressed")))

    def compare(key, fields, impl, baseline, accepted):
        grouped = {}
        for r in raw[key]:
            case = "/".join(str(r[k]) for k in fields)
            group = grouped.setdefault(case, {})
            if r[impl] in group:
                raise ValueError((key,case,r[impl]))
            group[r[impl]] = r
        for case, group in grouped.items():
            for candidate, x in group.items():
                if candidate in accepted:
                    ref = group[baseline]
                    if "result" in x and x["result"] != ref["result"]:
                        raise ValueError((key, case, "result"))
                    pair(key, case, baseline, candidate, ref, x)

    for r in raw["memory"]:
        r["code_hooks"] = r["guest_code_hooks"]
    compare("memory", ("operation","size","first_offset","second_offset"), "implementation",
            "c", {r["implementation"] for r in raw["memory"]}-{"c"})
    compare("dsp", ("operation","elements","alignment"), "implementation",
            "c", {"a32","a32_nopl","intrinsic"})
    compare("jpeg_guest", ("image",), "op", "table_rgb565", {"full_rgb565"})
    # The two selftests cover different suites and cannot be paired.
    crypto = {r["operation"]:r for r in raw["crypto_guest"] if r["impl"] == "c_portable"}
    for r in raw["crypto_guest"]:
        if r["impl"] != "c_portable" and r["elements"]:
            ref = crypto[r["operation"]]
            if ref["result"] != r["result"]:
                raise ValueError(r["operation"])
            pair("crypto_guest", r["operation"], ref["impl"], r["impl"], ref, r)
    compare("lz4_hot", ("pattern","chunk","operation"), "profile", "base", {"a32","small","speed","rev","sw","j5"})
    for r in raw["division"]:
        for fn in ("udivsi3", "divsi3", "umodsi3"):
            pair("division", f"{fn}/{r['num']}/{r['den']}", "divstd", "clz",
                 dict(code_hooks=r["___"+fn]), dict(code_hooks=r["_memopt_"+fn]))
    return rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--from-reports", action="store_true", help="reuse local reports without rebuilding")
    args = parser.parse_args()
    if not args.from_reports:
        generate()
    raw = load()
    rows = pairs(raw)
    write_report("unified", dict(platform="unicorn_arm1176_not_iphone",
                                 metric="guest_hooks_and_data_bytes", sources=raw), rows)
    print(sum(map(len, raw.values())), "source rows,", len(rows), "pairs in", OUT)
