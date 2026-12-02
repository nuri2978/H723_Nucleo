#!/usr/bin/env python3
"""
app_image.py - Bootloader için uygulama imajını imzalar ve Intel HEX üretir.

Komutlar:
  sign  <girdi.bin> <çıktı.bin> <çıktı.hex> <yükleme_adresi>
      0x400 ofsetindeki başlığa boyut ve CRC32 yazar, NO_CRC bayrağını temizler.
      CRC32 (zlib) [0, size) üzerinden, başlıktaki crc alanı sıfır kabul edilerek.

  merge <çıktı.hex> <a.hex> <b.hex> ...
      HEX dosyalarını birleştirir (ilk ST-Link yüklemesi için bootloader + uygulama).

  hex   <girdi.bin> <çıktı.hex> <yükleme_adresi>
      Ham bin'i Intel HEX'e çevirir.
"""
import struct
import sys
import zlib
from pathlib import Path

HDR_OFFSET = 0x400
HDR_MAGIC = 0x31505041          # "APP1" (core/boot/app_header.h)
FLAG_NO_CRC = 0x1
CRC_OFFSET = HDR_OFFSET + 12


def image_crc(img: bytes) -> int:
    """crc alanı sıfırlanmış imajın CRC32 değeri."""
    tmp = bytearray(img)
    tmp[CRC_OFFSET:CRC_OFFSET + 4] = b"\0\0\0\0"
    return zlib.crc32(bytes(tmp)) & 0xFFFFFFFF


def sign(img: bytes) -> bytes:
    """Başlığı doldurur ve imzalı imajı döndürür."""
    out = bytearray(img)
    while len(out) % 4:
        out.append(0xFF)
    magic, flags = struct.unpack_from("<II", out, HDR_OFFSET)
    if magic != HDR_MAGIC:
        raise SystemExit(f"app_image: 0x{HDR_OFFSET:x} ofsetinde başlık yok (magic=0x{magic:08x})")
    struct.pack_into("<III", out, HDR_OFFSET + 4, flags & ~FLAG_NO_CRC, len(out), 0)
    struct.pack_into("<I", out, CRC_OFFSET, image_crc(bytes(out)))
    return bytes(out)


def to_hex(data: bytes, base: int) -> str:
    """Intel HEX (tip 04 genişletilmiş doğrusal adres + tip 00 veri)."""
    def rec(addr16: int, rtype: int, payload: bytes) -> str:
        body = bytes([len(payload), addr16 >> 8, addr16 & 0xFF, rtype]) + payload
        return ":" + body.hex().upper() + f"{(-sum(body)) & 0xFF:02X}"

    lines, upper = [], None
    for off in range(0, len(data), 16):
        addr = base + off
        if addr >> 16 != upper:
            upper = addr >> 16
            lines.append(rec(0, 0x04, struct.pack(">H", upper)))
        lines.append(rec(addr & 0xFFFF, 0x00, data[off:off + 16]))
    lines.append(":00000001FF")
    return "\n".join(lines) + "\n"


def merge(files) -> str:
    """HEX dosyalarını EOF kayıtlarını atarak birleştirir."""
    lines = []
    for f in files:
        lines += [l for l in Path(f).read_text().splitlines() if l and l != ":00000001FF"]
    return "\n".join(lines) + "\n:00000001FF\n"


def main() -> None:
    """Komut satırı giriş noktası."""
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    cmd = sys.argv[1]
    if cmd == "sign" and len(sys.argv) == 6:
        img = sign(Path(sys.argv[2]).read_bytes())
        base = int(sys.argv[5], 0)
        Path(sys.argv[3]).write_bytes(img)
        Path(sys.argv[4]).write_text(to_hex(img, base))
        crc = struct.unpack_from("<I", img, CRC_OFFSET)[0]
        print(f"app_image: {len(img)} B, CRC32 0x{crc:08X} @ 0x{base:08X}")
    elif cmd == "hex" and len(sys.argv) == 5:
        Path(sys.argv[3]).write_text(to_hex(Path(sys.argv[2]).read_bytes(), int(sys.argv[4], 0)))
    elif cmd == "merge" and len(sys.argv) >= 4:
        Path(sys.argv[2]).write_text(merge(sys.argv[3:]))
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
