"""PC-only C vectors and guest fixture checksums. No ARM shim timing claims."""
from pathlib import Path
import subprocess as sp

SOURCES = ("cryptoarm_bench", "crypto", "crypto_selftest", "sha1", "cryptoarm_sha256",
           "cryptoarm_poly1305", "cryptoarm_ghash", "cryptoarm_ctr", "cryptoarm_gcm",
           "cryptoarm_host")
EXPECTED = dict(sha256_ct=3790, sha1_ct=2624, poly1305_tag=2027, ghash_ct=2544,
                ctr_ct=522772, gcm_ct=522524)


def main():
    directory = Path("out/research")
    directory.mkdir(exist_ok=True, parents=True)
    exe = directory/"cryptoarm.exe"
    sp.run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-fno-strict-aliasing", "-Iresearch",
            *(f"research/{name}.c" for name in SOURCES), "-o", exe], check=True)
    data = sp.check_output([exe], text=True)
    meta = {key: int(value) for prefix, key, value in
            (line.split() for line in data.splitlines() if line.startswith("META "))}
    for key, value in EXPECTED.items():
        if meta[key+"_checksum"] != value:
            raise ValueError(key)
    (directory/"cryptoarm_pc.txt").write_text(data)
    print(data)


if __name__ == "__main__":
    main()
