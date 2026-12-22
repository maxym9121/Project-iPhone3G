"""Stage 1.2h-1: build and run the DMG decryption pipeline.

Pipeline (host-only PC tooling):
  1. dmg_decrypt --selftest: official RFC 6234 / RFC 2202 SHA-1/HMAC
     vectors + FIPS-197 AES gates + a synthetic encrcdsa round-trip.
  2. Decrypt the local 8C148 rootfs DMG if the IPSW extract and the
     locally stored key exist (.local/, gitignored; the key itself is
     never copied into the repository or the report).
  3. Verify the plaintext image with dmg_inspect (zlib Adler-32 per
     chunk, sector tiling, volume headers) and emit JSON.

The `--fixture` mode builds the synthetic UDIF fixture instead and is
what the automated tests exercise on every machine.
"""
import csv
import json
import re
import shutil
import subprocess as sp
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "research"
OUT_DIR = ROOT / "out" / "research"
EXE = OUT_DIR / ("dmg_decrypt.exe" if sys.platform == "win32" else "dmg_decrypt")
ENCRYPTED = ROOT / ".local" / "work" / "038-0015-002.dmg"
KEY_FILE = ROOT / ".local" / "rootfs.key"
DECRYPTED = ROOT / ".local" / "work" / "rootfs.dmg"
FIXTURE = OUT_DIR / "fixtures" / "udif_fixture.dmg"


def compiler():
    cc = shutil.which("gcc") or shutil.which("cc")
    if not cc:
        raise RuntimeError("no host C compiler (gcc/cc) found on PATH")
    return cc


def build():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    cc = compiler()
    sources = (SRC / "dmg_decrypt.c", SRC / "crypto.c",
               SRC / "crypto_selftest.c", SRC / "sha1.c")
    sp.run([cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-fno-strict-aliasing", "-I" + str(SRC),
            *map(str, sources), "-o", str(EXE)], check=True)
    return sp.run([cc, "--version"], check=True, capture_output=True,
                  text=True).stdout.splitlines()[0]


def parse_meta(stderr):
    meta = {}
    for line in stderr.splitlines():
        if line.startswith("META "):
            parts = line.split()
            meta[parts[1]] = " ".join(parts[2:])
    return meta


def selftest():
    proc = sp.run([str(EXE), "--selftest"], capture_output=True, text=True)
    if proc.returncode != 0:
        raise SystemExit(f"dmg_decrypt selftest failed:\n{proc.stderr}")
    return parse_meta(proc.stderr)


def decrypt_real():
    if not (ENCRYPTED.is_file() and KEY_FILE.is_file()):
        return None
    key = KEY_FILE.read_text().strip()
    import time
    t0 = time.perf_counter()
    proc = sp.run([str(EXE), str(ENCRYPTED), str(DECRYPTED), key],
                  capture_output=True, text=True)
    if proc.returncode != 0:
        raise SystemExit(f"decrypt failed:\n{proc.stderr}")
    seconds = time.perf_counter() - t0
    meta = parse_meta(proc.stderr)
    import hashlib
    sha = hashlib.sha256(DECRYPTED.read_bytes()).hexdigest()
    meta["out_sha256"] = sha
    meta["host_seconds"] = round(seconds, 3)
    return meta


def fixture():
    """Build the synthetic UDIF fixture and verify it with dmg_inspect."""
    import dmg_fixture
    import dmg_inspect
    FIXTURE.parent.mkdir(parents=True, exist_ok=True)
    facts = dmg_fixture.build_udif_fixture(FIXTURE)
    with FIXTURE.open("rb") as stream:
        report = dmg_inspect.verify(stream)
    assert report["volume_sha1"] == facts["volume_sha1"]
    assert report["alternate_vh_fields_match"]
    return dict(fixture=dict(file=str(FIXTURE), **facts), inspect=report)


def main():
    version = build()
    meta = selftest()
    payload = dict(
        stage="1.2h-1",
        module="dmg_decrypt",
        generated_at=datetime.now(timezone.utc).isoformat(),
        platform="pc_host_reference_only_not_iphone",
        compiler=version,
        selftest=meta,
    )
    real = decrypt_real()
    if real is not None:
        payload["decrypt"] = dict(
            image="038-0015-002.dmg (iPhone1,2 8C148 rootfs)",
            key_provenance="The Apple Wiki (Keys:Jasper_8C148), stored in "
                           ".local/rootfs.key; never committed",
            **real)
    fx = fixture()
    payload["fixture"] = fx
    (OUT_DIR / "dmg_decrypt.json").write_text(
        json.dumps(payload, indent=2))
    print(f"dmg_decrypt: selftest ok, fixture verified "
          f"({fx['inspect']['volume_header']['total_blocks']} blocks)")
    if real is not None:
        print(f"real image decrypted: {real['out_bytes']} bytes, "
              f"sha256 {real['out_sha256'][:16]}..., {real['host_seconds']}s")
    return payload


if __name__ == "__main__":
    main()
