#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# H723 script derleyici: C -> wasm32 (.wasm) ve isteğe bağlı AOT (.aot)
#
#   ./build.sh blink.c            -> blink.wasm (+ wamrc PATH'teyse blink.aot)
#
# Kurallar (firmware sınırları):
#   - Linear memory tam 1 sayfa (64 KB): --initial/--max-memory=65536
#   - Shadow stack 8 KB
#   - libc yok (-nostdlib); yalnızca h723.h'deki host fonksiyonları
#   - Modül <= 32 KB
# ---------------------------------------------------------------------------
set -euo pipefail

SRC="${1:?kullanım: build.sh <kaynak.c>}"
OUT="${SRC%.*}"
HERE="$(cd "$(dirname "$0")" && pwd)"
CLANG="${CLANG:-clang}"
WAMRC="${WAMRC:-wamrc}"

"$CLANG" --target=wasm32 -O2 -nostdlib -I"$HERE" \
    -mcpu=mvp -mmutable-globals -msign-ext -mbulk-memory \
    -Wl,--no-entry -Wl,--export=run -Wl,--allow-undefined \
    -Wl,--initial-memory=65536 -Wl,--max-memory=65536 \
    -Wl,-z,stack-size=8192 -Wl,--strip-all \
    -o "$OUT.wasm" "$SRC"

SIZE=$(stat -c %s "$OUT.wasm")
echo "wasm: $OUT.wasm ($SIZE B)"
if [ "$SIZE" -gt 32768 ]; then
    echo "HATA: modül 32 KB sınırını aşıyor" >&2
    exit 1
fi

if command -v "$WAMRC" >/dev/null 2>&1; then
    # Firmware hard-float ABI ile derlendiği için --target-abi=eabihf gerekir.
    "$WAMRC" --target=thumbv7em --cpu=cortex-m7 --target-abi=eabihf \
        --size-level=3 --bounds-checks=1 -o "$OUT.aot" "$OUT.wasm"
    echo "aot : $OUT.aot ($(stat -c %s "$OUT.aot") B)"
else
    echo "(wamrc bulunamadı; .aot üretilmedi. README'ye bakın.)"
fi
