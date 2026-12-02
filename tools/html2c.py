#!/usr/bin/env python3
"""
html2c.py - web/index.html dosyasını firmware'e gömülecek C başlığına çevirir.

Adımlar:
  1. `const MOCK = true;` satırını `const MOCK = false;` yapar (bulamazsa hata).
  2. İçeriği gzip'ler (mtime=0 -> tekrarlanabilir çıktı, seviye 9).
  3. gzip verisinin SHA-256 özetinden ETag üretir.
  4. `web_index_html_gz[]`, `WEB_INDEX_HTML_GZ_LEN` ve `WEB_INDEX_ETAG` içeren
     başlık dosyasını yazar.

Kullanım: html2c.py <girdi.html> <çıktı.h>
"""
import gzip
import hashlib
import re
import sys
from pathlib import Path

MOCK_RE = re.compile(r"const\s+MOCK\s*=\s*true\s*;")


def disable_mock(html: str) -> str:
    """MOCK bayrağını false yapar; tam olarak bir eşleşme bekler."""
    new, count = MOCK_RE.subn("const MOCK = false;", html)
    if count != 1:
        raise SystemExit(f"html2c: 'const MOCK = true;' {count} kez bulundu (1 bekleniyordu)")
    return new


def to_c_array(data: bytes, per_line: int = 16) -> str:
    """Bayt dizisini C dizi başlatıcısı satırlarına çevirir."""
    lines = []
    for i in range(0, len(data), per_line):
        chunk = data[i:i + per_line]
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in chunk) + ",")
    return "\n".join(lines)


def main() -> None:
    """Komut satırı giriş noktası."""
    if len(sys.argv) != 3:
        raise SystemExit("kullanım: html2c.py <index.html> <web_index.h>")
    src, dst = Path(sys.argv[1]), Path(sys.argv[2])

    html = disable_mock(src.read_text(encoding="utf-8"))
    gz = gzip.compress(html.encode("utf-8"), compresslevel=9, mtime=0)
    etag = '"' + hashlib.sha256(gz).hexdigest()[:16] + '"'

    out = f"""/* Otomatik üretildi: tools/html2c.py <- {src.name}. ELLE DÜZENLEMEYİN. */
#ifndef WEB_INDEX_H
#define WEB_INDEX_H

#include <stdint.h>

#define WEB_INDEX_HTML_GZ_LEN {len(gz)}U
#define WEB_INDEX_ETAG        "\\"{etag.strip('"')}\\""

static const uint8_t web_index_html_gz[WEB_INDEX_HTML_GZ_LEN] = {{
{to_c_array(gz)}
}};

#endif /* WEB_INDEX_H */
"""
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_text(out, encoding="utf-8")
    print(f"html2c: {len(html.encode())} B -> {len(gz)} B gzip, ETag {etag}")


if __name__ == "__main__":
    main()
