#!/usr/bin/env python3
"""Generates the binary test fixtures used by integration_test.py.

Run from the repository root:  python3 tests/make_fixtures.py
Output directory: tests/fixtures/

Fixtures are crafted byte-for-byte from the format definitions in
include/epk1.h, include/epk2.h and src/symfile.c, so they double as
executable documentation of what the extractor accepts. The EPK2
fixture is AES-128-ECB encrypted with a key taken from keys/AES.key,
which exercises the real key-search + decryption path.
"""

import gzip
import hashlib
import io
import struct
import sys
from pathlib import Path

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "fixtures"
OUT.mkdir(parents=True, exist_ok=True)

INNER_TEXT = (b"epk2extract integration fixture payload\n"
              b"second line with some compressible content: " +
              b"0123456789abcdef" * 32 + b"\n")


def aes_ecb_encrypt(key: bytes, data: bytes) -> bytes:
    assert len(data) % 16 == 0
    enc = Cipher(algorithms.AES(key), modes.ECB()).encryptor()
    return enc.update(data) + enc.finalize()


def gzip_bytes(data: bytes) -> bytes:
    buf = io.BytesIO()
    with gzip.GzipFile(filename="inner.txt", mode="wb", fileobj=buf, mtime=0) as f:
        f.write(data)
    return buf.getvalue()


def read_aes_key() -> bytes:
    """Pick the well-known 'common' key from keys/AES.key."""
    for line in (ROOT / "keys" / "AES.key").read_text().splitlines():
        line = line.strip()
        if line.startswith("1F1E1D1C1B1A19180706050403020100"):
            return bytes.fromhex(line.split()[0])
    raise RuntimeError("test AES key not found in keys/AES.key")


# ---------------------------------------------------------------------------
def make_gzip_fixture() -> Path:
    path = OUT / "hello.txt.gz"
    path.write_bytes(gzip_bytes(INNER_TEXT))
    return path


def make_epk1_fixture() -> Path:
    payload = gzip_bytes(INNER_TEXT)
    # pakHeader_t is 128 bytes; the old-EPK1 writer copies
    # (pakRecord.size - 132) payload bytes starting right after it,
    # so the record size must be len(pak_header) + 4 + len(payload).
    pak_header = struct.pack(
        "<4sI15s105s", b"TEST", len(payload), b"TESTPLATFORM\x00\x00\x00", b"\x00" * 105)
    assert len(pak_header) == 128

    header_size = 4 + 4 + 4 + 20 * 8 + 4 + 32
    assert header_size == 208
    ota_id = b"TESTOTA".ljust(32, b"\x00")
    pak_rec = struct.pack("<II", header_size, len(pak_header) + 4 + len(payload))
    header = (
        b"epak"
        + struct.pack("<II", header_size + len(pak_header) + len(payload), 1)
        + pak_rec
        + b"\x00" * (19 * 8)
        + bytes([3, 2, 1, 0])  # fwVer -> version string "01.02.03"
        + ota_id
    )
    assert len(header) == header_size
    path = OUT / "test.epk1"
    path.write_bytes(header + pak_header + payload)
    return path


def make_epk2_fixture() -> Path:
    key = read_aes_key()
    pak_data = gzip_bytes(INNER_TEXT)
    pak_data += b"\x00" * ((-len(pak_data)) % 16)  # ECB block alignment

    # PAK_V2_HEADER_T (128 bytes)
    pak_header = struct.pack(
        "<4sI64sIIIIII4s24sI",
        b"TEST",               # imageType
        len(pak_data),         # imageSize
        b"TestModel".ljust(64, b"\x00"),
        0x01020304,            # swVersion
        20240101,              # swDate
        0,                     # devMode = RELEASE
        1,                     # segmentCount
        len(pak_data),         # segmentSize
        0,                     # segmentIndex
        b"MPAK",
        b"\x00" * 24,
        0,                     # segmentCrc32
    )
    assert len(pak_header) == 128

    # epk2_structure: signature(128) + header + crc32s + versions
    epk2_structure_size = 128 + 1332 + 64 * 4 + 4 + 16 + 16
    image_offset = epk2_structure_size - 128  # relative to epkHeader start
    # PAK_V2_LOCATION_T: imageOffset, imageSize, imageType[4],
    # imageVersion, segmentSize (20 bytes).
    image_location = struct.pack("<II4sII", image_offset, 128 + 128 + len(pak_data),
                                 b"TEST", 0, len(pak_data))
    assert len(image_location) == 20

    epk_header = (
        b"EPK2"                                   # fileType
        + struct.pack("<II", 128 + 128 + len(pak_data), 1)  # fileSize, fileNum
        + b"EPK2"                                 # epkMagic
        + bytes([0, 1, 2, 3])                     # epakVersion
        + b"TESTOTA".ljust(32, b"\x00")           # otaId
        + image_location
        + b"\x00" * (63 * 20)
    )
    assert len(epk_header) == 1332, len(epk_header)

    # The extractor ECB-decrypts floor(1332/16)=83 blocks and copies the
    # trailing 4 bytes (last, unused imageLocation entry) verbatim, so
    # encrypt the block-aligned prefix and leave the tail as-is.
    encrypted_header = aes_ecb_encrypt(key, epk_header[:1328]) + epk_header[1328:]

    # isFileEPK2() detects encrypted EPK2 files via the plaintext
    # version strings after the header (exactly two dots each), which
    # is how real firmware files are recognized before decryption.
    platform_version = b"05.10.03".ljust(16, b"\x00")
    sdk_version = b"04.07.01".ljust(16, b"\x00")
    blob = (
        b"\xAB" * 128                             # RSA signature (unchecked here)
        + encrypted_header
        + b"\x00" * (64 * 4 + 4)                  # crc32Info + reserved
        + platform_version
        + sdk_version
        + b"\xCD" * 128                           # PAK signature
        + pak_header
        + aes_ecb_encrypt(key, pak_data)
    )
    assert len(blob) == epk2_structure_size + 128 + 128 + len(pak_data)
    path = OUT / "test.epk2"
    path.write_bytes(blob)
    return path


def make_sym_fixture() -> Path:
    names = b"main_entry\x00helper_func\x00"
    # sym_name_off is relative to the has_dwarf field address, so the
    # first name sits at offset 4 (right after that field).
    entries = struct.pack("<III", 0x1000, 0x1100, 4) + \
        struct.pack("<III", 0x2000, 0x21C0, 4 + len(b"main_entry\x00"))
    tail = struct.pack("<I", 0) + struct.pack("<I", 0) + names  # has_hash, has_dwarf
    size = len(entries) + len(tail)
    header = struct.pack("<IIIII", 0xB12791EE, 0, size, 2, size - len(entries))
    path = OUT / "test.sym"
    path.write_bytes(header + entries + tail)
    return path


def make_truncated_gzip() -> Path:
    data = gzip_bytes(INNER_TEXT)
    path = OUT / "truncated.gz"
    path.write_bytes(data[: max(10, len(data) // 3)])
    return path


def make_squashfs_fixture() -> bool:
    """Create test.squashfs with a system mksquashfs when available.

    The committed fixture was produced this way; regenerating is only
    needed after changing its contents. Returns True when produced.
    """
    import shutil
    import subprocess
    import tempfile

    mksquashfs = shutil.which("mksquashfs")
    if not mksquashfs:
        print("mksquashfs not found; keeping committed test.squashfs fixture")
        return False
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "root"
        (root / "sub").mkdir(parents=True)
        (root / "hello.txt").write_bytes(b"squashfs fixture file\n")
        (root / "sub" / "data.bin").write_bytes(bytes(range(256)) * 100)
        out = OUT / "test.squashfs"
        subprocess.run(
            [mksquashfs, str(root), str(out), "-noappend", "-comp", "gzip",
             "-quiet", "-no-xattrs"],
            check=True)
    print(f"wrote {out.relative_to(ROOT)} ({out.stat().st_size} bytes)")
    return True


def main() -> int:
    made = [
        make_gzip_fixture(),
        make_epk1_fixture(),
        make_epk2_fixture(),
        make_sym_fixture(),
        make_truncated_gzip(),
    ]
    (OUT / "random.bin").write_bytes(bytes(range(256)) * 4)
    (OUT / "empty.bin").write_bytes(b"")
    made.append(OUT / "random.bin")
    made.append(OUT / "empty.bin")
    for p in made:
        print(f"wrote {p.relative_to(ROOT)} ({p.stat().st_size} bytes)")
    print("inner payload sha256:", hashlib.sha256(INNER_TEXT).hexdigest())
    return 0


if __name__ == "__main__":
    sys.exit(main())
