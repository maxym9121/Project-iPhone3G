"""Stage 1.2h-1: read-only HFS+/HFSX walker and extractor for the
decrypted iPhoneOS root filesystem.

Walks the catalog B-tree over a udif.VirtualDisk, resolves extents
(including the extents-overflow B-tree), and copies every regular file
into a destination tree. Symlinks, hardlinks and device nodes cannot be
reproduced faithfully on Windows, so they are recorded in the JSON
manifest instead of fabricated. Verifies the walked file/folder counts
against the volume header and asserts the expected build from
SystemVersion.plist.

All HFS+ on-disk structures are big-endian (TN1150). No Apple data is
embedded here; the tool works on any HFS+/HFSX volume.
"""
import argparse
import json
import plistlib
import struct
import sys
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import udif

DEFAULT_DMG = Path(".local/work/rootfs.dmg")
DEFAULT_OUT = Path(".local/root")
ROOT_CNID = 2
MIN_USABLE_CNID = 16

KIND_FOLDER = 1
KIND_FILE = 2
KIND_FOLDER_THREAD = 3
KIND_FILE_THREAD = 4

SYMLINK_TYPE = b"slnk"
HARDLINK_TYPE = b"hlnk"

# Windows forbids \x00 and <>:"|?* anywhere and trailing dots/spaces;
# HFS+ only forbids '/'. Sanitized per component for extraction, with
# the conflict count reported in the stats.
INVALID = set('\x00<>:"|?*')


def sanitize_component(name):
    out = "".join("_" if ch in INVALID else ch for ch in name)
    stripped = out.rstrip(" .")
    if stripped != out:
        out = stripped + "_"
    return out

# HFSPlusCatalogFile field offsets within the record data.
OFF_BSD_MODE = 42      # permissions.owner u32@32, group@36, flags@40, mode u16@42
OFF_BSD_DEV = 44       # special u32
OFF_USERINFO = 48      # FinderInfo: type(4) creator(4)
OFF_DATA_SIZE = 88     # dataFork: logicalSize u64
OFF_DATA_EXT = 104     # dataFork extents: 8 x (start u32, count u32)
OFF_RSRC_SIZE = 168    # resourceFork: logicalSize u64


class BTree:
    """Minimal read-only HFS+ B-tree (TN1150) over a named fork."""

    def __init__(self, volume, which):
        self.volume = volume
        self.which = which
        head = volume.read_fork_bytes(which, 0, 112)
        # BTHeaderRec starts at node offset 14.
        (self.root_node,) = struct.unpack_from(">I", head, 16)
        (self.leaf_records,) = struct.unpack_from(">I", head, 20)
        (self.first_leaf,) = struct.unpack_from(">I", head, 24)
        (self.last_leaf,) = struct.unpack_from(">I", head, 28)
        (self.node_size,) = struct.unpack_from(">H", head, 32)
        (self.max_key_len,) = struct.unpack_from(">H", head, 34)
        assert self.node_size in (512, 1024, 2048, 4096, 8192, 16384, 32768), \
            "bad node size"
        # Catalog: 516 (keyLen + parent + UTF-16 name up to 255 chars).
        # Extents: 10 (keyLen + fileID + startBlock).
        assert self.max_key_len in (10, 516), "unexpected b-tree key size"

    def node(self, number):
        return self.volume.read_fork_bytes(self.which, number * self.node_size,
                                           self.node_size)

    def _record_bounds(self, buf):
        """(start, end) of every record in a node, from the offset table.

        TN1150: the table is stored in reverse order at the end of the
        node -- entry 0 (record 0) sits in the last two bytes, and there
        are num+1 entries: entry `num` is the free-space offset, i.e.
        the end of the last record."""
        num, = struct.unpack_from(">H", buf, 10)
        assert num >= 1, "empty node"
        offs = [struct.unpack_from(">H", buf, self.node_size - 2 * (1 + i))[0]
                for i in range(num + 1)]
        for a1, a2 in zip(offs, offs[1:]):
            assert a1 < a2, "record offsets not monotonic"
        assert offs[0] >= 14, "first record overlaps node descriptor"
        assert offs[num] <= self.node_size, "free space beyond node"
        return [(offs[i], offs[i + 1]) for i in range(num)]

    def leaf_records_iter(self):
        """Walk the leaf chain forward, yielding (node_no, start, end)."""
        seen = set()
        node_no = self.first_leaf
        count = 0
        while node_no != 0:
            assert node_no not in seen, "leaf chain cycle"
            seen.add(node_no)
            buf = self.node(node_no)
            kind, height = struct.unpack_from(">bB", buf, 8)
            assert kind == -1, f"node {node_no} is not a leaf (kind={kind})"
            for start, end in self._record_bounds(buf):
                yield node_no, start, end
                count += 1
            node_no, = struct.unpack_from(">i", buf, 0)
        assert count == self.leaf_records, \
            f"leaf records {count} != header {self.leaf_records}"


class Volume:
    def __init__(self, disk):
        self.disk = disk
        vh = disk.read(1024, 512)
        assert vh[:2] in (b"HX", b"H+"), "not an HFS+/HFSX volume"
        (self.block_size, self.total_blocks, self.free_blocks) = \
            struct.unpack_from(">III", vh, 0x28)
        self.file_count, self.folder_count = struct.unpack_from(">II", vh, 0x20)
        self.forks = {}
        for name, off in (("extents", 192), ("catalog", 272)):
            size, = struct.unpack_from(">Q", vh, off)
            clump, blocks = struct.unpack_from(">II", vh, off + 8)
            extents = [struct.unpack_from(">II", vh, off + 16 + 8 * i)
                       for i in range(8)]
            self.forks[name] = dict(size=size, clump=clump, blocks=blocks,
                                    extents=[e for e in extents if e[1]])
        self.btrees = {name: BTree(self, name) for name in self.forks}
        self._overflow = None

    def _fork_read(self, which, offset, length):
        """Read [offset, offset+length) from a fork described by extents."""
        fork = self.forks[which]
        pos = 0
        out = bytearray()
        remaining = length
        for start, count in fork["extents"]:
            span = count * self.block_size
            if remaining > 0 and pos + span > offset:
                within = max(0, offset - pos)
                take = min(span - within, remaining)
                phys = start * self.block_size + within
                out += self.disk.read(phys, take)
                remaining -= take
            pos += span
            if remaining <= 0:
                break
        assert remaining == 0, f"fork {which} extents too short"
        return bytes(out)

    def read_fork_bytes(self, which, offset, length):
        return self._fork_read(which, offset, length)

    def overflow_extents(self):
        """fileID -> sorted list of (startBlock, physBlock, blocks)."""
        if self._overflow is not None:
            return self._overflow
        tree = self.btrees["extents"]
        out = {}
        for node_no, a, b in tree.leaf_records_iter():
            buf = tree.node(node_no)
            klen, = struct.unpack_from(">H", buf, a)
            file_id, start_block = struct.unpack_from(">II", buf, a + 2)
            data_off = a + 2 + klen
            data_off += (data_off - a) & 1
            for i in range(8):
                sb, bc = struct.unpack_from(">II", buf, data_off + 8 * i)
                if bc:
                    out.setdefault(file_id, []).append((start_block, sb, bc))
        for v in out.values():
            v.sort()
        self._overflow = out
        return out

    def file_extents(self, file_id, base_extents):
        """Merged sorted extent list [(logicalBlock, physBlock, blocks)]."""
        ext = []
        logical = 0
        for start, count in base_extents:
            if count:
                ext.append((logical, start, count))
                logical += count
        for start_block, phys, blocks in self.overflow_extents().get(file_id, []):
            ext.append((start_block, phys, blocks))
        ext.sort()
        merged = []
        for logical, phys, blocks in ext:
            if merged and merged[-1][0] + merged[-1][2] == logical:
                merged[-1] = (merged[-1][0], merged[-1][1],
                              merged[-1][2] + blocks)
            else:
                merged.append((logical, phys, blocks))
        return merged

    def read_file(self, file_id, base_extents, length):
        """Read `length` bytes of a file fork, following overflow extents."""
        ext = self.file_extents(file_id, base_extents)
        block_size = self.block_size
        out = bytearray()
        pos = 0
        for _logical, phys, blocks in ext:
            if pos >= length:
                break
            take = min(blocks * block_size, length - pos)
            if take > 0:
                out += self.disk.read(phys * block_size, take)
                pos += take
        assert len(out) == length, \
            f"file {file_id}: got {len(out)} of {length} bytes"
        return bytes(out)

    def walk_catalog(self):
        """Yield (parent_id, name, kind, record_data, cnid) for every
        folder/file record (threads skipped)."""
        tree = self.btrees["catalog"]
        for node_no, a, b in tree.leaf_records_iter():
            buf = tree.node(node_no)
            klen, = struct.unpack_from(">H", buf, a)
            parent, name_len = struct.unpack_from(">IH", buf, a + 2)
            name = buf[a + 8:a + 8 + 2 * name_len].decode("utf-16-be")
            data_off = a + 2 + klen
            data_off += (data_off - a) & 1
            kind, = struct.unpack_from(">H", buf, data_off)
            if kind in (KIND_FOLDER_THREAD, KIND_FILE_THREAD):
                continue
            cnid, = struct.unpack_from(">I", buf, data_off + 8)
            yield parent, name, kind, buf[data_off:b], cnid


def extract(volume, dest):
    files = {}
    folders = {}
    n_files = n_folders = 0
    for parent, name, kind, rec, cnid in volume.walk_catalog():
        if cnid < MIN_USABLE_CNID:
            continue
        if kind == KIND_FOLDER:
            n_folders += 1
            folders[cnid] = (parent, name)
        else:
            n_files += 1
            files[cnid] = (parent, name, rec)
    assert n_files == volume.file_count, \
        f"catalog files {n_files} != volume header {volume.file_count}"
    assert n_folders == volume.folder_count, \
        f"catalog folders {n_folders} != volume header {volume.folder_count}"

    sanitized = 0

    def path_of(parent, name):
        nonlocal sanitized
        parts = [name]
        cur = parent
        while cur != ROOT_CNID:
            cur_parent, cur_name = folders[cur]
            parts.append(cur_name)
            cur = cur_parent
        out = "/".join(sanitize_component(p) for p in reversed(parts))
        if out != "/".join(reversed(parts)):
            sanitized += 1
        return out

    manifest = dict(files=[], symlinks=[], hardlinks=[], devices=[])
    dest.mkdir(parents=True, exist_ok=True)
    total_bytes = 0
    largest = []
    for cnid, (parent, name, rec) in sorted(files.items()):
        ftype = rec[OFF_USERINFO:OFF_USERINFO + 4]
        mode, dev = struct.unpack_from(">HI", rec, OFF_BSD_MODE)
        logical_size, = struct.unpack_from(">Q", rec, OFF_DATA_SIZE)
        rsrc_size, = struct.unpack_from(">Q", rec, OFF_RSRC_SIZE)
        data_ext = [struct.unpack_from(">II", rec, OFF_DATA_EXT + 8 * i)
                    for i in range(8)]
        rel = path_of(parent, name)
        if ftype == SYMLINK_TYPE:
            target = volume.read_file(cnid, data_ext, logical_size)
            manifest["symlinks"].append(dict(path="/" + rel,
                                             target=target.decode("utf8", "replace")))
            continue
        if ftype == HARDLINK_TYPE:
            manifest["hardlinks"].append(dict(path="/" + rel,
                                              size=logical_size))
            continue
        if mode & 0xF000 in (0x2000, 0x6000):
            manifest["devices"].append(dict(path="/" + rel, mode=mode,
                                            device=dev))
            continue
        if logical_size:
            data = volume.read_file(cnid, data_ext, logical_size)
            out = dest / rel
            out.parent.mkdir(parents=True, exist_ok=True)
            out.write_bytes(data)
            total_bytes += logical_size
            manifest["files"].append(dict(path="/" + rel, size=logical_size))
            largest.append((logical_size, "/" + rel))
        else:
            out = dest / rel
            out.parent.mkdir(parents=True, exist_ok=True)
            out.touch()
        if rsrc_size:
            manifest.setdefault("resource_forks", []).append(
                dict(path="/" + rel, size=rsrc_size))

    largest.sort(reverse=True)
    manifest["stats"] = dict(
        files=n_files, folders=n_folders,
        symlinks=len(manifest["symlinks"]),
        hardlinks=len(manifest["hardlinks"]),
        devices=len(manifest["devices"]),
        resource_forks=len(manifest.get("resource_forks", [])),
        extracted_files=len(manifest["files"]),
        extracted_bytes=total_bytes,
        sanitized_names=sanitized,
        largest=[dict(size=s, path=p) for s, p in largest[:10]],
        volume_header=dict(file_count=volume.file_count,
                           folder_count=volume.folder_count,
                           block_size=volume.block_size,
                           total_blocks=volume.total_blocks,
                           free_blocks=volume.free_blocks),
    )
    return manifest


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("dmg", nargs="?", type=Path, default=DEFAULT_DMG)
    cli.add_argument("dest", nargs="?", type=Path, default=DEFAULT_OUT)
    cli.add_argument("--cache-copy", type=Path,
                     default=Path(".local/dyld_shared_cache_armv6"))
    cli.add_argument("--out", type=Path,
                     default=Path("out/research/fs_extract.json"))
    cli.add_argument("--expect-build", default="8C148")
    args = cli.parse_args()
    with args.dmg.open("rb") as stream:
        stream.seek(0, 2)
        stream.seek(stream.tell() - 512)
        koly = udif.parse_koly(stream.read(512))
        plist = udif.load_resource_plist(stream, koly)
        hfsx = [d for i, n, d in udif.blkx_entries(plist) if "Apple_HFSX" in n]
        assert len(hfsx) == 1, "expected one Apple_HFSX partition"
        disk = udif.VirtualDisk(stream, udif.parse_mish(hfsx[0]))
        volume = Volume(disk)
        manifest = extract(volume, args.dest)
    version_plist = (args.dest /
                     "System/Library/CoreServices/SystemVersion.plist")
    sv = plistlib.loads(version_plist.read_bytes())
    assert sv["ProductBuildVersion"] == args.expect_build, \
        f"SystemVersion says {sv['ProductBuildVersion']}"
    cache = (args.dest /
             "System/Library/Caches/com.apple.dyld/dyld_shared_cache_armv6")
    assert cache.is_file(), "dyld shared cache missing"
    if args.cache_copy:
        args.cache_copy.write_bytes(cache.read_bytes())
    manifest["stats"]["system_version"] = dict(
        name=sv["ProductName"], version=sv["ProductVersion"],
        build=sv["ProductBuildVersion"])
    manifest["stats"]["dyld_cache_bytes"] = cache.stat().st_size
    manifest["stats"]["extracted_at"] = datetime.now(timezone.utc).isoformat()
    manifest["stats"]["platform"] = "pc_host_reference_only_not_iphone"
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(manifest, indent=2))
    s = manifest["stats"]
    print(f"hfsx_extract: {s['extracted_files']} files, "
          f"{s['extracted_bytes']} bytes, {s['symlinks']} symlinks, "
          f"{s['hardlinks']} hardlinks, {s['devices']} devices")
    print(f"build {s['system_version']['build']}, "
          f"dyld cache {s['dyld_cache_bytes']} bytes")


if __name__ == "__main__":
    main()
