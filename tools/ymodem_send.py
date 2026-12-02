#!/usr/bin/env python3
"""
ymodem_send.py - Dosyayı seri port üzerinden YMODEM (1K, CRC-16) ile gönderir.

PuTTY ve MobaXterm'de YMODEM gönderimi yoktur. Bu araçla:
  1. PuTTY/MobaXterm'de bootloader menüsünden "Uygulama > YMODEM ile güncelle"
     (ya da komut satırında "app update") seçin. "...YMODEM ile gönderin" yazısını görün.
  2. PuTTY/MobaXterm oturumunu kapatın (port serbest kalsın). Bootloader 60 sn bekler.
  3. Çalıştırın:   python ymodem_send.py COM5 app_blinky_signed.bin
  4. Bitince PuTTY/MobaXterm'i yeniden açıp Enter'a basın.

Script yükleme (.lua) için de aynı şekilde kullanılabilir.

Gereksinim: pip install pyserial
"""
import argparse
import os
import sys
import time

SOH, STX, EOT, ACK, NAK, CAN, CRC_C = 0x01, 0x02, 0x04, 0x06, 0x15, 0x18, 0x43
MAX_RETRY = 10


def crc16_xmodem(data: bytes) -> int:
    """CRC-16/XMODEM (poly 0x1021, init 0)."""
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) if crc & 0x8000 else (crc << 1)
            crc &= 0xFFFF
    return crc


class Sender:
    """Bayt G/Ç'si verilen bir akış üzerinde YMODEM gönderici."""

    def __init__(self, read_byte, write, log=print):
        self.read_byte = read_byte      # (timeout_s) -> int | None
        self.write = write              # (bytes) -> None
        self.log = log

    def wait_for(self, wanted, timeout_s):
        """Beklenen baytlardan biri gelene kadar okur; diğerlerini atar."""
        end = time.monotonic() + timeout_s
        while time.monotonic() < end:
            c = self.read_byte(max(0.0, end - time.monotonic()))
            if c is None:
                continue
            if c in wanted:
                return c
            if c == CAN:
                raise RuntimeError("alıcı iptal etti (CAN)")
        return None

    def send_block(self, num, payload, size):
        """Bloğu gönderir, ACK bekler (NAK'ta tekrarlar)."""
        data = payload.ljust(size, b"\x1a" if num != 0 else b"\0")
        crc = crc16_xmodem(data)
        frame = bytes([SOH if size == 128 else STX, num & 0xFF, 0xFF - (num & 0xFF)]) + data + \
            bytes([crc >> 8, crc & 0xFF])
        for _ in range(MAX_RETRY):
            self.write(frame)
            r = self.wait_for({ACK, NAK}, 10)
            if r == ACK:
                return
        raise RuntimeError(f"blok {num} kabul edilmedi")

    def send(self, name, data, start_timeout_s=60):
        """Tek dosyalık YMODEM oturumu."""
        self.log("Alıcı bekleniyor ('C')...")
        if self.wait_for({CRC_C}, start_timeout_s) is None:
            raise RuntimeError("alıcı başlamadı (bootloader YMODEM beklemede mi?)")
        header = name.encode() + b"\0" + str(len(data)).encode() + b"\0"
        self.send_block(0, header, 128)
        if self.wait_for({CRC_C}, 30) is None:       # alıcı veriye hazır
            raise RuntimeError("alıcı veri için 'C' göndermedi")
        num, off = 1, 0
        while off < len(data):
            chunk = data[off:off + 1024]
            self.send_block(num, chunk, 1024 if len(chunk) > 128 else 128)
            off += len(chunk)
            num += 1
            self.log(f"\r  {off}/{len(data)} bayt (%{off * 100 // len(data)})", end="")
        self.log("")
        for _ in range(MAX_RETRY):                      # EOT -> NAK, EOT -> ACK
            self.write(bytes([EOT]))
            if self.wait_for({ACK, NAK}, 10) == ACK:
                break
        if self.wait_for({CRC_C}, 10) is not None:      # oturum sonu: boş blok 0
            self.send_block(0, b"", 128)


def main() -> None:
    """Komut satırı giriş noktası."""
    ap = argparse.ArgumentParser(description="YMODEM ile dosya gönder (bootloader güncellemesi, .lua yükleme)")
    ap.add_argument("port", help="seri port (ör. COM5, /dev/ttyACM0)")
    ap.add_argument("file", help="gönderilecek dosya (ör. app_blinky_signed.bin)")
    ap.add_argument("-b", "--baud", type=int, default=115200)
    args = ap.parse_args()

    try:
        import serial
    except ImportError:
        sys.exit("pyserial gerekli: pip install pyserial")

    data = open(args.file, "rb").read()
    with serial.Serial(args.port, args.baud, timeout=0.1) as ser:
        def read_byte(timeout_s):
            ser.timeout = min(timeout_s, 0.5)
            b = ser.read(1)
            return b[0] if b else None

        sender = Sender(read_byte, ser.write, log=lambda *a, **k: print(*a, **k, flush=True))
        try:
            sender.send(os.path.basename(args.file), data)
        except RuntimeError as e:
            sys.exit(f"Hata: {e}")
    print("Gönderildi. Terminali yeniden açıp sonucu görebilirsiniz.")


if __name__ == "__main__":
    main()
