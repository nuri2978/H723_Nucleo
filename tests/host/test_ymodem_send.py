#!/usr/bin/env python3
"""tools/ymodem_send.py göndericisini bootloader'ın C alıcısına (ym_rx) karşı test eder."""
import os
import select
import subprocess
import sys
import tempfile

sys.path.insert(0, sys.argv[2])
from ymodem_send import Sender  # noqa: E402


def run(size: int) -> None:
    """size baytlık rastgele dosyayı gönderir ve alınanla karşılaştırır."""
    data = os.urandom(size)
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "out.bin")
        p = subprocess.Popen([sys.argv[1], out], stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)

        def read_byte(timeout_s):
            r, _, _ = select.select([p.stdout], [], [], timeout_s)
            if not r:
                return None
            b = os.read(p.stdout.fileno(), 1)
            return b[0] if b else None

        Sender(read_byte, p.stdin.write, log=lambda *a, **k: None).send("t.bin", data, 5)
        rc = p.wait(10)
        assert rc == 0, f"alıcı sonucu {rc}"
        assert open(out, "rb").read() == data, f"{size} bayt: içerik farklı"


for n in (1, 127, 128, 129, 1024, 1025, 5000, 2212, 40000):
    run(n)
print("ymodem_send: OK")
