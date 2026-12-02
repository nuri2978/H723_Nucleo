#!/usr/bin/env python3
"""
gen_pinmap.py - STM32H723ZG pin fonksiyon tablosunu üretir (firmware/script/pinmap_h723.h).

Kaynak: ST'nin resmi pin veritabanı (CubeMX'in de kullandığı)
  https://github.com/STMicroelectronics/STM32_open_pin_data
    mcu/STM32H723ZGTx.xml                     -> her pinin sinyalleri
    mcu/IP/GPIO-STM32H72_gpio_v1_0_Modes.xml  -> sinyallerin AF numaraları

Kullanım: gen_pinmap.py <STM32H723ZGTx.xml> <GPIO-...Modes.xml> <çıktı.h>

Dahil edilenler (script'lerin seçebileceği çevre birimleri):
  ADC1/2/3 pozitif girişleri, DAC1_OUT1/2, TIMx_CHy (PWM; tümleyen CHxN hariç),
  I2Cx_SCL/SDA, SPIx_SCK/MISO/MOSI, USART/UARTx_TX/RX.
Hariç: USART3 (ST-Link konsolu), LPUART1, LPTIM, HRTIM; ayrıca "_C" analog
anahtar pinleri. Pinlerin script'e verilip verilmeyeceğine ayrıca pin
yöneticisinin izin listesi (SCRIPT_ALLOWED_PINS) karar verir.
"""
import re
import sys
import xml.etree.ElementTree as ET

NS = {"m": "http://dummy.com"}
PIN_RE = re.compile(r"^P([A-K])(\d{1,2})$")

FUNCS = [
    ("PF_ADC",      re.compile(r"^ADC(\d)_INP(\d+)$")),
    ("PF_DAC",      re.compile(r"^DAC(1)_OUT(\d)$")),
    ("PF_PWM",      re.compile(r"^TIM(\d+)_CH(\d)$")),
    ("PF_I2C_SCL",  re.compile(r"^I2C(\d)_SCL$")),
    ("PF_I2C_SDA",  re.compile(r"^I2C(\d)_SDA$")),
    ("PF_SPI_SCK",  re.compile(r"^SPI(\d)_SCK$")),
    ("PF_SPI_MISO", re.compile(r"^SPI(\d)_MISO$")),
    ("PF_SPI_MOSI", re.compile(r"^SPI(\d)_MOSI$")),
    ("PF_UART_TX",  re.compile(r"^U(?:S)?ART(\d+)_TX$")),
    ("PF_UART_RX",  re.compile(r"^U(?:S)?ART(\d+)_RX$")),
]
EXCLUDED_UART = {3}          # konsol
EXCLUDED_TIM = {6, 7}        # TIM6 = HAL tick, TIM7 kanalsız


def strip_ns(tag: str) -> str:
    """XML ad alanını etiketten atar."""
    return tag.split("}", 1)[-1]


def load_signals(mcu_xml: str):
    """Pin -> sinyal listesi."""
    pins = {}
    for el in ET.parse(mcu_xml).getroot():
        if strip_ns(el.tag) != "Pin":
            continue
        name = el.get("Name")
        if not PIN_RE.match(name):
            continue
        pins[name] = [s.get("Name") for s in el if strip_ns(s.tag) == "Signal"]
    return pins


def load_af(gpio_xml: str):
    """(pin, sinyal) -> AF numarası."""
    af = {}
    for gp in ET.parse(gpio_xml).getroot():
        if strip_ns(gp.tag) != "GPIO_Pin":
            continue
        pin = gp.get("Name")
        for ps in gp:
            if strip_ns(ps.tag) != "PinSignal":
                continue
            for v in ps.iter():
                if strip_ns(v.tag) == "PossibleValue" and v.text and v.text.startswith("GPIO_AF"):
                    af[(pin, ps.get("Name"))] = int(re.match(r"GPIO_AF(\d+)_", v.text).group(1))
    return af


def build(pins, af):
    """Tablo satırları: (port, pin, func, inst, ch, af)."""
    rows = []
    for name, sigs in pins.items():
        m = PIN_RE.match(name)
        port, num = ord(m.group(1)) - ord("A"), int(m.group(2))
        if port > 7:
            continue
        for sig in sigs:
            for func, rx in FUNCS:
                mm = rx.match(sig)
                if not mm:
                    continue
                inst = int(mm.group(1))
                ch = int(mm.group(2)) if rx.groups >= 2 else 0
                if func.startswith("PF_UART") and inst in EXCLUDED_UART:
                    continue
                if func == "PF_PWM" and inst in EXCLUDED_TIM:
                    continue
                if func in ("PF_ADC", "PF_DAC"):
                    alt = 0                      # analog: AF yok
                else:
                    alt = af.get((name, sig))
                    if alt is None:
                        continue
                rows.append((port, num, func, inst, ch, alt, sig))
    rows.sort(key=lambda r: (r[0], r[1], r[2], r[3]))
    return rows


def main() -> None:
    """Komut satırı giriş noktası."""
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    rows = build(load_signals(sys.argv[1]), load_af(sys.argv[2]))
    lines = [f"    {{ {p}, {n:2d}, {f:<11s}, {i:2d}, {c:2d}, {a:2d} }}, /* P{chr(65 + p)}{n} {s} */"
             for p, n, f, i, c, a, s in rows]
    out = f"""/* Otomatik üretildi: tools/gen_pinmap.py (ST STM32_open_pin_data, STM32H723ZGTx). ELLE DÜZENLEMEYİN. */
#ifndef PINMAP_H723_H
#define PINMAP_H723_H

#include "script/pinmap.h"

static const pinmap_entry_t k_pinmap[] = {{
{chr(10).join(lines)}
}};

#define PINMAP_COUNT (sizeof k_pinmap / sizeof k_pinmap[0])

#endif /* PINMAP_H723_H */
"""
    with open(sys.argv[3], "w", encoding="utf-8") as f:
        f.write(out)
    print(f"gen_pinmap: {len(rows)} satır")


if __name__ == "__main__":
    main()
