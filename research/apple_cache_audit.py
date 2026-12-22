"""Stage 1.2h verification: completeness audit of the 8C148 dyld cache.

Three read-only passes, all derived numbers and paths (no Apple binary
text is ever written here or into the reports):

  (a) every entry of the dyld_v1 armv6 shared cache image table: mapped
      file offset, Mach-O magic validity (0xfeedface / 0xcefaedfe),
      cputype/filetype, segment-derived size and the linkedit-truncation
      flag the loader clamps on.  The 1.2h census used only the valid
      subset; this pass quantifies exactly what the truncated cache is
      missing.

  (b) exhaustive Mach-O sweep of the extracted root filesystem tree
      (thin ARM, thin 64-bit and fat binaries), including an explicit
      presence check for the frameworks the shared cache lacks
      (CoreFoundation / Foundation / UIKit / CoreGraphics / libSystem.B).

  (c) the restore/update ramdisk volumes, if the decrypted DMGs from
      stage 1.2h-1 are already in .local/work (they are never decrypted
      again here): the same Mach-O sweep over the HFS+ catalog, plus a
      provenance note for the source IMG3 payloads inside the IPSW zip.

When the local Apple tree (.local) is absent the tool prints a skip
notice and exits 0, so repository checks stay green on machines without
the image.
"""
import argparse
import json
import sys
import zipfile
from datetime import datetime, timezone
from pathlib import Path
from struct import unpack_from

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "native"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from image32 import Image, cache_index, need

THIN_MAGIC = {0xfeedface, 0xcefaedfe}
ALL_MAGICS = {0xfeedface, 0xcefaedfe, 0xfeedfacf, 0xcafebabe, 0xbebafeca}
# 0xfeedface (MH_MAGIC) is what a little-endian file yields when the
# header word is read little-endian; 0xcefaedfe (MH_CIGAM) means the
# file was written big-endian. Fat magics are big-endian on disk.
MAGIC_NAMES = {0xfeedface: "thin_32_le", 0xcefaedfe: "thin_32_be",
               0xfeedfacf: "thin_64_le", 0xcafebabe: "fat_be",
               0xbebafeca: "fat_le"}
CPU_NAMES = {12: "arm"}
FILETYPE_NAMES = {1: "relocatable", 2: "executable", 3: "fixed_vm",
                  4: "core", 5: "preload", 6: "dylib", 7: "dylinker",
                  8: "bundle", 9: "dylib_stub", 10: "dsym", 11: "kext_bundle"}

FRAMEWORKS_PROBES = ["CoreFoundation", "Foundation", "UIKit",
                     "CoreGraphics", "libSystem.B"]


def read_c_string(b, off, limit=1024):
    if not 0 <= off < len(b):
        return None
    stop = b.find(b"\0", off, min(len(b), off + limit))
    if stop <= off:
        return None
    try:
        return b[off:stop].decode("utf8", "replace")
    except UnicodeDecodeError:
        return None


def peek_magic(b, off):
    if off + 4 > len(b):
        return None
    magic, = unpack_from("<I", b, off)
    return magic if magic in ALL_MAGICS else None


def macho_facts(b, off):
    """Derived header facts at a Mach-O offset (thin or fat)."""
    magic, = unpack_from("<I", b, off)
    kind = "fat" if magic in (0xcafebabe, 0xbebafeca) else "thin"
    facts = dict(kind=kind, magic=MAGIC_NAMES[magic])
    if kind == "fat":
        count, = unpack_from(">I", b, off + 4)
        need(count <= 64, "fat arch count")
        archs = []
        for i in range(count):
            cpu, sub, aoff, asize, align = unpack_from(">5I", b, off + 8 + 20 * i)
            archs.append(dict(cputype=cpu, cpusubtype=sub, offset=aoff,
                              size=asize))
        facts["fat_archs"] = archs
        facts["cputypes"] = sorted({a["cputype"] for a in archs})
        armv6 = [a for a in archs if a["cputype"] == 12]
        facts["armv6_slice"] = bool(armv6)
        facts["filetype"] = None
        return facts
    cputype, cpusubtype, filetype, ncmds = unpack_from("<4I", b, off + 4)
    facts.update(cputype=cputype, cpusubtype=cpusubtype & 0xFFFFFF,
                 filetype=filetype, ncmds=ncmds,
                 cputype_name=CPU_NAMES.get(cputype, str(cputype)),
                 filetype_name=FILETYPE_NAMES.get(filetype, str(filetype)))
    return facts


def audit_cache(cache_path):
    """(a) full inventory of every cache image-table entry."""
    b = cache_path.read_bytes()
    need(b[:7] == b"dyld_v1" and b"armv6" in b[:16], "legacy armv6 cache")
    mo, mc, io, ic = unpack_from("<4I", b, 16)
    maps = [unpack_from("<QQQII", b, mo + 32 * i) for i in range(mc)]
    mappings = [dict(address=hex(a), size=hex(s), file_offset=hex(o),
                     max_prot=mp, init_prot=ip)
                for a, s, o, mp, ip in maps]

    def map_offset(va):
        for start, size, off, _mp, _ip in maps:
            if start <= va < start + size:
                return off + va - start
        return None

    index = cache_index(b)
    entries = []
    for i in range(ic):
        va, mtime, inode, pathoff, _pad = unpack_from("<QQQII", b, io + 32 * i)
        path = read_c_string(b, pathoff)
        good_path = bool(path) and path.startswith("/")
        off = map_offset(va)
        entry = dict(index=i, address=hex(va),
                     path=path if good_path else None,
                     path_offset=pathoff, inode=inode,
                     mapped_offset=hex(off) if off is not None else None)
        if not good_path or off is None:
            entry.update(state="stale_entry", valid_macho=False)
            entries.append(entry)
            continue
        magic = peek_magic(b, off)
        if magic not in THIN_MAGIC:
            entry.update(state="indexed_no_macho", valid_macho=False,
                         magic=MAGIC_NAMES.get(magic, hex(magic) if magic is not None else None))
            entries.append(entry)
            continue
        entry.update(state="valid_image", valid_macho=True,
                     **macho_facts(b, off))
        try:
            img = Image(b, off, cache=True)
        except Exception as err:
            entry.update(parse_error=str(err))
            entries.append(entry)
            continue
        vmsize = sum(vs for _a, vs in img.vm)
        file_end = max([o + s for _a, o, s, _p in img.segs] or [0]) - off
        entry.update(truncated=bool(img.truncated),
                     vmsize=vmsize, mapped_file_bytes=file_end,
                     symtab_symbols=len(img.syms),
                     segments=[hex(a) for a, _s in img.vm])
        entries.append(entry)

    valid = [e for e in entries if e["valid_macho"]]
    summary = dict(
        header=dict(magic=b[:16].rstrip(b"\0").decode("ascii", "replace"),
                    mappings=mc, entries=ic, cache_bytes=len(b)),
        mappings=mappings,
        entries_total=ic,
        entries_indexed=len(index),
        entries_with_valid_path=sum(
            1 for e in entries if e["path"] is not None),
        valid_images=len(valid),
        stale_or_invalid=ic - len(valid),
        valid_with_parse_error=sum(1 for e in valid if "parse_error" in e),
        valid_truncated=sum(1 for e in valid if e.get("truncated")),
        valid_complete=sum(1 for e in valid if not e.get("truncated")),
        stale_no_path=ic - sum(1 for e in entries if e["path"] is not None),
        stale_unmapped=sum(1 for e in entries
                           if e["path"] is not None and e["mapped_offset"] is None),
        stale_bad_magic=sum(1 for e in entries
                            if e["path"] is not None and e["mapped_offset"] is not None
                            and not e["valid_macho"]),
        cputypes=sorted({e.get("cputype") for e in valid if "cputype" in e}),
        filetypes=sorted({e.get("filetype") for e in valid if "filetype" in e}),
        vmsize_total=sum(e.get("vmsize", 0) for e in valid),
    )
    return b, summary, entries


def scan_tree_macho(root):
    """(b) every file in the tree whose first word is any Mach-O magic."""
    rows = []
    scanned = 0
    for path in sorted(root.rglob("*")):
        if not path.is_file():
            continue
        scanned += 1
        with path.open("rb") as f:
            head = f.read(4)
        if len(head) < 4:
            continue
        magic, = unpack_from("<I", head)
        if magic not in ALL_MAGICS:
            continue
        size = path.stat().st_size
        with path.open("rb") as f:
            b = f.read(min(size, 4096))
        rel = "/" + path.relative_to(root).as_posix()
        row = dict(path=rel, bytes=size, magic=MAGIC_NAMES[magic])
        try:
            row.update(macho_facts(b, 0))
        except Exception as err:
            row["header_error"] = str(err)
        if row.get("kind") == "thin":
            try:
                img = Image(path.read_bytes())
                row.update(parse_ok=True, symtab_symbols=len(img.syms),
                           vmsize=sum(vs for _a, vs in img.vm),
                           install=img.install)
            except Exception as err:
                row.update(parse_ok=False, parse_error=str(err))
        rows.append(row)
    return rows, scanned


class _RawReader:
    """read(offset, length) over a raw decrypted HFS+ volume file.

    Reads past the physical EOF (a fork extent that reaches into the
    volume's last blocks while the snapshot file is a few bytes short)
    are zero-padded and counted, never silently ignored."""

    def __init__(self, path):
        self._f = open(path, "rb")
        self.total_bytes = path.stat().st_size
        self.padded_reads = []

    def read(self, offset, length):
        self._f.seek(offset)
        data = self._f.read(max(0, min(length, self.total_bytes - offset)))
        if len(data) < length:
            self.padded_reads.append((offset, length, len(data)))
            data += b"\0" * (length - len(data))
        return data


def scan_volume_macho(dmg):
    """Mach-O sweep of a decrypted DMG volume via its HFS+ catalog.

    Accepts both the UDIF data forks the extractor produces (rootfs) and
    the raw decrypted volume images the ramdisks are stored as."""
    import udif
    from hfsx_extract import Volume
    with dmg.open("rb") as stream:
        stream.seek(-512, 2)
        is_udif = stream.read(4) == b"koly"
    if is_udif:
        with dmg.open("rb") as stream:
            stream.seek(0, 2)
            stream.seek(stream.tell() - 512)
            koly = udif.parse_koly(stream.read(512))
            plist = udif.load_resource_plist(stream, koly)
            hfs = [d for _i, n, d in udif.blkx_entries(plist)
                   if "Apple_HFS" in n]
            if len(hfs) != 1:
                return [], dict(container="udif",
                                skipped="no Apple_HFS partition")
            disk = udif.VirtualDisk(stream, udif.parse_mish(hfs[0]))
            return _sweep_volume(Volume(disk), container="udif")
    with dmg.open("rb") as stream:
        stream.seek(1024)
        sig = stream.read(2)
    if sig not in (b"HX", b"H+"):
        return [], dict(container="unknown",
                        skipped="neither UDIF nor HFS+/HFSX volume")
    return _sweep_volume(Volume(_RawReader(dmg)), container="raw_hfs_volume")


def _sweep_volume(volume, container):
    """Catalog walk + first-word magic check over an open HFS+ Volume."""
    from hfsx_extract import (KIND_FILE, OFF_DATA_SIZE, OFF_DATA_EXT)
    rows = []
    files = folders = 0
    records = {}
    for parent, name, kind, rec, cnid in volume.walk_catalog():
        if kind == 1:
            folders += 1
            records[cnid] = ("dir", parent, name, None)
        elif kind == KIND_FILE:
            files += 1
            records[cnid] = ("file", parent, name, rec)

    def path_of(parent, name):
        parts = [name]
        cur = parent
        while cur != 2 and cur in records:
            _k, cur_parent, cur_name, _r = records[cur]
            parts.append(cur_name)
            cur = cur_parent
        return "/" + "/".join(reversed(parts))

    for cnid, (kind, parent, name, rec) in records.items():
        if kind != "file" or rec is None:
            continue
        logical_size, = unpack_from(">Q", rec, OFF_DATA_SIZE)  # HFS+: BE
        if logical_size < 4:
            continue
        data_ext = [unpack_from(">II", rec, OFF_DATA_EXT + 8 * i)
                    for i in range(8)]
        head = volume.read_file(cnid, data_ext, min(logical_size, 4096))
        magic, = unpack_from("<I", head)
        if magic not in ALL_MAGICS:
            continue
        row = dict(path=path_of(parent, name), bytes=logical_size,
                   magic=MAGIC_NAMES[magic])
        try:
            row.update(macho_facts(head, 0))
        except Exception as err:
            row["header_error"] = str(err)
        rows.append(row)
    meta = dict(container=container, volume_bytes=volume.disk.total_bytes,
                catalog_files=files, catalog_folders=folders)
    if getattr(volume.disk, "padded_reads", None):
        meta["zero_padded_reads"] = volume.disk.padded_reads
    return rows, meta


def _payload_kind(path):
    with path.open("rb") as f:
        head = f.read(8)
        f.seek(-512, 2)
        tail = f.read(4)
        f.seek(1024)
        sig = f.read(2)
    if head[:4] == b"Img3":
        return "img3_container"
    if head[:8] == b"encrcdsa":
        return "encrcdsa_encrypted_dmg"
    if tail == b"koly":
        return "udif"
    if sig in (b"HX", b"H+"):
        return "raw_hfs_volume"
    return "unknown"


def img3_provenance(work_dir):
    """Record which source payloads exist, without decrypting anything."""
    facts = {}
    ipsw = Path(".local/iPhone1,2_4.2.1_8C148_Restore.ipsw")
    payloads = {}
    if work_dir.is_dir():
        for p in sorted(work_dir.glob("*.dmg")):
            payloads[p.name] = _payload_kind(p)
    facts["payloads_in_work"] = payloads
    if ipsw.is_file():
        with zipfile.ZipFile(ipsw) as z:
            names = [i.filename for i in z.infolist()
                     if i.filename.endswith((".dmg", ".dmg.restore",
                                             ".img3"))]
        facts["ipsw"] = dict(path=str(ipsw), volume_payloads=sorted(names))
    else:
        facts["ipsw"] = None
    return facts


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("--cache", type=Path,
                     default=Path(".local/dyld_shared_cache_armv6"))
    cli.add_argument("--root", type=Path, default=Path(".local/root"))
    cli.add_argument("--work", type=Path, default=Path(".local/work"))
    cli.add_argument("--out", type=Path,
                     default=Path("out/research/verify/cache_full_audit.json"))
    cli.add_argument("--macho-out", type=Path,
                     default=Path("out/research/verify/macho_inventory.json"))
    args = cli.parse_args()
    if not args.cache.is_file() or not args.root.is_dir():
        print("apple_cache_audit: SKIP - .local Apple tree not present "
              "(cache audit needs the extracted 8C148 root filesystem)")
        return 0

    b, summary, entries = audit_cache(args.cache)
    payload = dict(
        stage="1.2h-verify",
        platform="static_analysis_of_apple_binaries_not_a_device_measurement",
        generated_at=datetime.now(timezone.utc).isoformat(),
        source=str(args.cache),
        summary=summary,
        entries=entries,
    )
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(payload, indent=2))

    rows, scanned = scan_tree_macho(args.root)
    for row in rows:
        row["source"] = "rootfs_tree"
    rd_meta = {}
    for vol, label in ((args.work / "restore_rd.dmg", "restore_ramdisk"),
                       (args.work / "update_rd.dmg", "update_ramdisk")):
        if vol.is_file():
            rd_rows, rd_meta[label] = scan_volume_macho(vol)
            for row in rd_rows:
                row["source"] = label
            rows.extend(rd_rows)
        else:
            rd_meta[label] = dict(status="decrypted volume not present")
    lowered = [(row["path"], row) for row in rows]
    frameworks = {}
    for probe in FRAMEWORKS_PROBES:
        hits = sorted({p for p, _r in lowered if probe.lower() in p.lower()})
        binary_hits = [p for p in hits
                       if Path(p).name.lower() in
                       (probe.lower(), (probe + ".dylib").lower())]
        frameworks[probe] = dict(any_path_matches=hits,
                                 binary_file_present=bool(binary_hits),
                                 binary_paths=binary_hits)
    ramdisk_rows = [row for row in rows if row["source"] != "rootfs_tree"]
    macho_payload = dict(
        stage="1.2h-verify",
        platform="static_analysis_of_apple_binaries_not_a_device_measurement",
        generated_at=datetime.now(timezone.utc).isoformat(),
        root=str(args.root),
        files_scanned=scanned,
        macho_files=len(rows),
        rootfs_macho_files=sum(1 for r in rows if r["source"] == "rootfs_tree"),
        cputypes=sorted({r.get("cputype") for r in rows if "cputype" in r}),
        filetypes=sorted({r.get("filetype") for r in rows if "filetype" in r}),
        kind_counts={k: sum(1 for r in rows if r.get("kind") == k)
                     for k in ("thin", "fat")},
        ramdisks=rd_meta,
        ramdisk_macho_files=len(ramdisk_rows),
        frameworks_absent_from_tree={
            k: not v["binary_file_present"] for k, v in frameworks.items()},
        framework_probes=frameworks,
        provenance=img3_provenance(args.work),
        results=rows,
    )
    args.macho_out.write_text(json.dumps(macho_payload, indent=2))

    print(f"cache audit: {summary['entries_total']} entries, "
          f"{summary['valid_images']} valid, "
          f"{summary['stale_or_invalid']} stale/invalid, "
          f"{summary['valid_truncated']} truncated linkedit")
    print(f"tree scan: {scanned} files, {macho_payload['macho_files']} Mach-O "
          f"({macho_payload['ramdisk_macho_files']} in ramdisks)")
    for probe, fact in frameworks.items():
        print(f"  {probe}: binary present={fact['binary_file_present']} "
              f"({len(fact['any_path_matches'])} path hits)")
    print(f"wrote {args.out} and {args.macho_out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
