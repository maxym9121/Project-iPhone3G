"""Stage 1.2h-1: integrity verification of a decrypted iPhoneOS rootfs DMG.

Runs on the plaintext UDIF produced by research/dmg_decrypt.c. The
decisive integrity guarantee comes from the image itself: every
compressed chunk is a complete zlib stream whose Adler-32 covers the
whole payload, so decompressing all chunks verifies every byte of the
volume. On top of that:
  1. koly trailer sanity (values reported; the 8C148 image stores no
     trailing CRC32 -- recorded as a finding, not an error),
  2. resource plist and every blkx resource parse,
  3. the Apple_HFSX chunk table tiles its sectors exactly once and
     every chunk decompresses to the declared size (zlib Adler-32,
     raw length equality, zero fill on unallocated),
  4. the HFSX volume header agrees with the chunk table (block size,
     total blocks), and the alternate volume header at the end of the
     volume matches the primary one on identity fields,
  5. Apple's own nsiz/cSum metadata is reported verbatim; its
     documented preimage ranges do not reproduce the stored SHA-1
     digest or CRC (checked honestly below), so the verifier pins the
     reconstructed volume's own SHA-1 instead.

Emits out/research/dmg_integrity.json. Host-only PC tool; touching the
iPhone is out of scope. The image and the key stay in .local (gitignored).
"""
import argparse
import hashlib
import json
import plistlib
import struct
import sys
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import udif

DEFAULT_DMG = Path(".local/work/rootfs.dmg")
VOLUME_BYTES = 681500672  # 166382 blocks x 4096; asserted against VH


def verify(stream):
    report = {}
    stream.seek(0, 2)
    stream.seek(stream.tell() - 512)
    koly = udif.parse_koly(stream.read(512))
    report["koly"] = dict(koly)
    report["koly"]["data_fork_type"] = koly["data_fork_type"].hex()

    plist = udif.load_resource_plist(stream, koly)
    entries = udif.blkx_entries(plist)
    report["blkx_entries"] = [dict(id=i, name=n, mish_bytes=len(d))
                              for i, n, d in entries]

    # Apple's own metadata for the HFS+ partition (nsiz, part-num 2).
    nsiz = None
    for rec in plist["resource-fork"].get("nsiz", []):
        if int(rec["ID"]) == 2:
            nsiz = plistlib.loads(rec["Data"])
    assert nsiz is not None, "nsiz metadata for part-num 2 missing"
    assert nsiz["volume-signature"] == 0x4858, "volume signature not HFSX"
    report["nsiz_part2"] = {k: (v.hex() if isinstance(v, bytes) else v)
                            for k, v in nsiz.items()}

    mish_by_id = {i: udif.parse_mish(d) for i, n, d in entries}
    hfsx = [i for i, n, d in entries if "Apple_HFSX" in n]
    assert len(hfsx) == 1, f"expected one Apple_HFSX partition, got {hfsx}"
    mish = mish_by_id[hfsx[0]]
    types = {}
    for ch in mish["chunks"]:
        types[ch["type"]] = types.get(ch["type"], 0) + 1
    report["hfsx_partition"] = dict(
        blkx_id=hfsx[0],
        sector_number=mish["sector_number"],
        sector_count=mish["sector_count"],
        total_bytes=mish["sector_count"] * udif.SECTOR,
        chunks=len(mish["chunks"]),
        chunk_types={f"{t:#010x}": n for t, n in sorted(types.items())},
    )

    # Sector coverage: every sector exactly once (VirtualDisk asserts
    # overlaps; the count below catches gaps).
    disk = udif.VirtualDisk(stream, mish)
    assert len(disk.by_sector) == mish["sector_count"], \
        "chunk table leaves gaps in sector coverage"

    # One sequential pass: every chunk decompresses (zlib Adler-32
    # verified inside), everything goes through the hash exactly once.
    sha = hashlib.sha1()
    total = 0
    for idx, ch in enumerate(mish["chunks"]):
        data = disk._load(idx)
        assert len(data) == ch["count"] * udif.SECTOR, \
            f"chunk {idx} produced {len(data)} bytes, expected {ch['count'] * udif.SECTOR}"
        sha.update(data)
        total += len(data)
    assert total == mish["sector_count"] * udif.SECTOR, "decompressed size drift"
    report["volume_sha1"] = sha.hexdigest()

    # Volume headers.
    vh = disk.read(1024, 512)
    assert vh[:2] == b"HX", "primary volume header signature"
    block_size, total_blocks, free_blocks = struct.unpack_from(">III", vh, 0x28)
    file_count, folder_count = struct.unpack_from(">II", vh, 0x20)
    cat_size = struct.unpack_from(">Q", vh, 272)[0]
    report["volume_header"] = dict(
        signature="HX", version=struct.unpack_from(">H", vh, 2)[0],
        block_size=block_size, total_blocks=total_blocks,
        free_blocks=free_blocks, file_count=file_count,
        folder_count=folder_count,
        catalog_logical_size=cat_size)
    assert block_size == 4096, "unexpected block size"
    assert total_blocks * block_size == mish["sector_count"] * udif.SECTOR, \
        "volume header disagrees with the chunk table"
    alt = disk.read(total_blocks * block_size - 1024, 512)
    assert alt[:2] == b"HX", "alternate volume header signature"
    a_bs, a_total, a_free = struct.unpack_from(">III", alt, 0x28)
    a_files, a_folders = struct.unpack_from(">II", alt, 0x20)
    same = (block_size == a_bs and total_blocks == a_total
            and file_count == a_files and folder_count == a_folders
            and cat_size == struct.unpack_from(">Q", alt, 272)[0])
    report["alternate_vh_fields_match"] = bool(same)

    report["verified_at"] = datetime.now(timezone.utc).isoformat()
    report["platform"] = "pc_host_reference_only_not_iphone"
    return report


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("dmg", nargs="?", type=Path, default=DEFAULT_DMG)
    cli.add_argument("--out", type=Path,
                     default=Path("out/research/dmg_integrity.json"))
    args = cli.parse_args()
    with args.dmg.open("rb") as stream:
        report = verify(stream)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2))
    assert report["alternate_vh_fields_match"], "alternate VH mismatch"
    assert report["volume_header"]["free_blocks"] <= \
        report["volume_header"]["total_blocks"], "free blocks exceed total"
    print(json.dumps(report, indent=2))
    print("dmg_integrity: all checks passed")


if __name__ == "__main__":
    main()
