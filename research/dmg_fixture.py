"""Synthetic UDIF fixture for the DMG pipeline tests (no Apple data).

Builds a small unencrypted UDIF image shaped exactly like the output of
research/dmg_decrypt.c on an iPhoneOS rootfs: koly trailer, resource
XML plist with one blkx "mish" table (zlib/raw/zero chunks) and an nsiz
record, plus a minimal fake HFSX volume header pair. The fixture
exercises udif.py and dmg_inspect.py end to end without any Apple
firmware content.
"""
import base64
import hashlib
import plistlib
import struct
import zlib

SECTOR = 512
BLOCKSIZE = 4096
VOLUME_SECTORS = 512  # 256 KiB volume = 64 blocks of 4096


def _be32(v):
    return struct.pack(">I", v)


def _be64(v):
    return struct.pack(">Q", v)


def build_fixture_volume():
    """256 KiB volume with a fake HFSX VH at 1024 and alt VH at end-1024."""
    vol = bytearray(VOLUME_SECTORS * SECTOR)
    # deterministic payload first so the hash is stable across machines;
    # the volume headers are written afterwards and never overwritten
    x = 0x12345678
    for i in range(len(vol)):
        if i % 7 == 0:
            x = (x * 1103515245 + 12345) & 0xFFFFFFFF
            vol[i] = (x >> 16) & 0xFF
    vh = bytearray(512)
    vh[0:2] = b"HX"
    struct.pack_into(">H", vh, 2, 5)                       # version
    struct.pack_into(">II", vh, 0x20, 3, 1)                # fileCount, folderCount
    struct.pack_into(">III", vh, 0x28, BLOCKSIZE, 64, 7)   # blockSize, total, free
    struct.pack_into(">Q", vh, 272, 16384)                 # catalog logical size
    vol[1024:1536] = vh
    vol[len(vol) - 1024:len(vol) - 512] = vh               # alternate VH
    return bytes(vol)


def _mish(volume):
    """One zlib chunk per 256 sectors (128 KiB) covering everything."""
    chunks = []
    coff = 401  # keep the real-image quirk: data fork head of 401 bytes
    blobs = []
    step = 256
    for s in range(0, VOLUME_SECTORS, step):
        n = min(step, VOLUME_SECTORS - s)
        blob = zlib.compress(volume[s * SECTOR:(s + n) * SECTOR], 9)
        blobs.append(blob)
        chunks.append(dict(type=0x80000005, sector=s, count=n,
                           offset=coff, length=len(blob)))
        coff += len(blob)
    data = bytearray(b"mish")
    data += struct.pack(">I", 1)                 # version
    data += _be64(72) + _be64(VOLUME_SECTORS)    # sectorNumber, sectorCount
    data += _be64(0)                             # dataOffset
    data += struct.pack(">II", 0x208, 0x80000005)
    data += bytes(0xF4 - len(data))
    # Chunk entries start right at 0xF4; the 8C148 tables carry no
    # explicit count field and neither does this fixture.
    for c in chunks:
        data += struct.pack(">IIQQQQ", c["type"], 0, c["sector"], c["count"],
                            c["offset"], c["length"])
    data += struct.pack(">IIQQQQ", 0xFFFFFFFF, 0, 0, 0, 0, 0)
    return bytes(data), blobs


def build_udif_fixture(dest_path):
    """Write a complete synthetic UDIF file; return its integrity facts."""
    volume = build_fixture_volume()
    mish, blobs = _mish(volume)
    data = bytearray(b"\0" * 401)  # the unmapped data-fork head quirk
    for blob in blobs:
        data += blob
    assert len(data) == 401 + sum(len(b) for b in blobs)

    # resource plist: blkx entry (ID 4, Apple_HFSX) + nsiz metadata
    vol_sha = hashlib.sha1(volume).hexdigest()
    nsiz = dict(
        **{"SHA-1-digest": bytes.fromhex(vol_sha),
           "block-checksum-2": 0, "bytes": VOLUME_SECTORS * SECTOR,
           "date": 0, "part-num": 2, "version": 6,
           "volume-signature": 0x4858}
    )
    blkx_entry = dict(ID="4", Name="disk image (Apple_HFSX : 5)",
                      Attributes="0x0050", Data=mish)
    ddm_entry = dict(ID="-1", Name="Driver Descriptor Map (DDM : 0)",
                     Attributes="0x0050",
                     Data=b"mish" + struct.pack(">I", 1) + bytes(276))
    plist = {"resource-fork": {"blkx": [ddm_entry, blkx_entry],
                               "nsiz": [dict(ID="2", Attributes="0x0000",
                                             Data=plistlib.dumps(nsiz))]}}
    xml = plistlib.dumps(plist)

    body = bytes(data) + xml
    koly = bytearray(512)
    koly[0:4] = b"koly"
    struct.pack_into(">III", koly, 4, 4, 512, 1)  # koly fields are big-endian
    struct.pack_into(">QQQ", koly, 0x20, len(data), 0, 0)  # dataForkLength at 0x20
    struct.pack_into(">QQ", koly, 0x188, len(data), len(xml))
    struct.pack_into("<I", koly, 0x1FC, 0)
    out = body + bytes(koly)
    # udif.load_resource_plist seeks data_fork_length and reads to EOF
    dest_path.write_bytes(out)
    return dict(volume_sha1=vol_sha, data_fork_length=len(data),
                xml_length=len(xml), total=len(out))
