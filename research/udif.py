"""Read-only UDIF support for the decrypted iPhoneOS root filesystem DMG.

Stage 1.2h-1. The input is the OUTPUT of research/dmg_decrypt.c: an
unencrypted UDIF image ("koly" trailer, XML plist after the data fork,
"mish" blkx resources with zlib/raw/zero chunks). Parsing is little- or
big-endian exactly as each structure specifies; all offsets come from
the structures themselves, never hard-coded.

Reads are strictly sequential/random on an already-opened file object;
nothing here writes to the image. No Apple data is embedded in this
file -- it works on any UDIF with the same on-disk format.
"""
import base64
import plistlib
import struct
import zlib

CHUNK_ZERO = 0x00000000
CHUNK_RAW = 0x00000001
CHUNK_UNALLOCATED = 0x00000002
CHUNK_ADC = 0x80000004
CHUNK_ZLIB = 0x80000005
CHUNK_BZIP2 = 0x80000006
CHUNK_SPARSE = 0x7FFFFFFE
CHUNK_TERM = 0xFFFFFFFF
CHUNK_HEADER = 0xF4  # mish header size before the 40-byte chunk entries
SECTOR = 512


def u32be(b, o):
    return struct.unpack_from(">I", b, o)[0]


def u64be(b, o):
    return struct.unpack_from(">Q", b, o)[0]


def parse_koly(buf):
    """Parse the 512-byte UDIF trailer (koly). Field offsets follow the
    UDIFResourceFile layout; sanity-checked, not trusted blindly."""
    assert buf[:4] == b"koly", "not a UDIF trailer"
    version, hsize, flags = struct.unpack_from(">III", buf, 4)
    assert version == 4 and hsize == 512, "unexpected koly version"
    out = dict(version=version, header_size=hsize, flags=flags,
               running_data_fork_offset=u64be(buf, 0x10),
               data_fork_offset=u64be(buf, 0x18),
               data_fork_length=u64be(buf, 0x20),
               rsrc_fork_offset=u64be(buf, 0x28),
               rsrc_fork_length=u64be(buf, 0x30),
               segment_number=u32be(buf, 0x38),
               segment_count=u32be(buf, 0x3C),
               segment_id=buf[0x40:0x50].hex(),
               data_fork_type=buf[0x50:0x54],
               trailing_crc32=struct.unpack_from("<I", buf, 0x1FC)[0])
    return out


def load_resource_plist(stream, koly):
    """The iPhoneOS images keep the resource XML after the data fork."""
    stream.seek(koly["data_fork_length"])
    xml = stream.read()
    start = xml.find(b"<?xml")
    assert start >= 0, "resource plist not found after data fork"
    end = xml.rfind(b"</plist>")
    assert end > start, "unterminated resource plist"
    return plistlib.loads(xml[start:end + 8])


def blkx_entries(plist):
    """Return [(id:int, name:str, mish_bytes)] for every blkx entry."""
    out = []
    for entry in plist["resource-fork"]["blkx"]:
        out.append((int(entry["ID"]), entry.get("Name", ""), entry["Data"]))
    return out


def parse_mish(data):
    assert data[:4] == b"mish", "not a blkx resource"
    sector_number = u64be(data, 0x08)
    sector_count = u64be(data, 0x10)
    data_offset = u64be(data, 0x18)
    buffer_size = u32be(data, 0x20)
    method = u32be(data, 0x24)
    chunks = []
    pos = CHUNK_HEADER
    while pos + 40 <= len(data):
        ctype, comment, snum, scnt, coff, clen = struct.unpack_from(
            ">IIQQQQ", data, pos)
        if ctype == CHUNK_TERM:
            break
        assert snum + scnt <= sector_count, \
            f"chunk covers sectors beyond the table ({snum}+{scnt})"
        chunks.append(dict(type=ctype, comment=comment, sector=snum,
                           count=scnt, offset=coff, length=clen))
        pos += 40
    return dict(sector_number=sector_number, sector_count=sector_count,
                data_offset=data_offset, buffer_size=buffer_size,
                method=method, chunks=chunks)


def decompress_chunk(chunk, blob):
    """Return the uncompressed bytes of one chunk, verified by type."""
    t, clen, scnt = chunk["type"], chunk["length"], chunk["count"]
    if t in (CHUNK_ZERO, CHUNK_UNALLOCATED, CHUNK_SPARSE):
        assert clen == 0, "zero chunk carries data"
        return b"\0" * (scnt * SECTOR)
    if t == CHUNK_RAW:
        assert clen == scnt * SECTOR, "raw chunk size mismatch"
        return blob
    if t == CHUNK_ZLIB:
        out = zlib.decompress(blob)
        assert len(out) == scnt * SECTOR, "zlib chunk size mismatch"
        return out
    raise ValueError(f"unsupported chunk type {t:#x}")


class VirtualDisk:
    """Sparse view over the mish chunk table of one UDIF data fork.

    Keeps a bounded LRU of decompressed chunks so a full-tree walk
    stays within tens of MiB of memory. read() returns exactly the
    requested bytes and only serves sectors covered by the chunk table.
    """

    def __init__(self, stream, mish, cache_chunks=48):
        self.stream = stream
        self.mish = mish
        self.total_bytes = mish["sector_count"] * SECTOR
        self.by_sector = {}
        for i, ch in enumerate(mish["chunks"]):
            for s in range(ch["sector"], ch["sector"] + ch["count"]):
                assert s not in self.by_sector, "overlapping chunk sectors"
                self.by_sector[s] = i
        self.cache = {}
        self.cache_order = []
        self.cache_limit = cache_chunks
        self.stats = dict(chunk_reads=0, chunk_hits=0)

    def _load(self, idx):
        if idx in self.cache:
            self.cache_order.remove(idx)
            self.cache_order.append(idx)
            self.stats["chunk_hits"] += 1
            return self.cache[idx]
        ch = self.mish["chunks"][idx]
        self.stream.seek(ch["offset"])
        blob = self.stream.read(ch["length"])
        data = decompress_chunk(ch, blob)
        self.cache[idx] = data
        self.cache_order.append(idx)
        if len(self.cache_order) > self.cache_limit:
            old = self.cache_order.pop(0)
            del self.cache[old]
        self.stats["chunk_reads"] += 1
        return data

    def read(self, offset, length):
        assert 0 <= offset and offset + length <= self.total_bytes, "out of range"
        out = bytearray()
        while length:
            sector = offset // SECTOR
            assert sector in self.by_sector, f"sector {sector} not mapped"
            idx = self.by_sector[sector]
            ch = self.mish["chunks"][idx]
            data = self._load(idx)
            base = ch["sector"] * SECTOR
            start = offset - base
            assert 0 <= start < len(data), "chunk offset out of range"
            take = min(len(data) - start, length)
            out += data[start:start + take]
            offset += take
            length -= take
        return bytes(out)
