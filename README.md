# NUCLEO-H723ZG Web Konsolu + WASM Script Motoru

STM32H723ZG (Cortex-M7) için FreeRTOS + lwIP tabanlı firmware. Ethernet üzerinden
gzip'li bir web arayüzü (`web/index.html`) ve JSON REST API sunar.

> Durum: **Adım 5** tamamlandı. Çalışanlar: Ethernet, lwIP, HTTP sunucusu, WASM script motoru,
> `GET /`, `/api/health`, `/api/tasks`, oturum/RBAC, kullanıcı ve rol uçları,
> FlashDB depolama, UART terminali. Varsayılan giriş: `admin` / `admin123`.

## Gerekenler

| Araç | Sürüm |
|---|---|
| arm-none-eabi-gcc | 12+ (13.2 ile test edildi) |
| CMake | 3.22+ |
| Ninja | herhangi |
| Python | 3.8+ (`tools/html2c.py`) |

## Derleme

```bash
git clone --recursive https://github.com/nuri2978/H723_Nucleo.git
cd H723_Nucleo
# (klonlarken --recursive unutulduysa)
git submodule update --init --recursive

cmake --preset release          # veya: debug
cmake --build --preset release
```

Çıktılar `build/release/` altında: `h723_fw.elf`, `h723_fw.bin`, `h723_fw.hex`, `h723_fw.map`.

`release-bl` preset'i uygulamayı bootloader arkasına (0x08020000) yerleştirir.

### Karta yükleme

```bash
STM32_Programmer_CLI -c port=SWD -w build/release/h723_fw.hex -v -rst
```

### PC birim testleri

```bash
cmake -S tests/host -B build/host -G Ninja
cmake --build build/host && ctest --test-dir build/host --output-on-failure
```

## 550 MHz notu

H723 550 MHz'e yalnızca **CPUFREQ_BOOST** option bit'i set iken çıkabilir; aksi halde
firmware 520 MHz'de çalışır (açılış logunda yazar). Bit'i bir kez set etmek için:

```bash
STM32_Programmer_CLI -c port=SWD -ob CPUFREQ_BOOST=1
```

## Bellek yerleşimi

| Bölge | Adres | Boyut | Kullanım |
|---|---|---|---|
| Flash sektör 0 | 0x08000000 | 128 KB | Bootloader (`release-bl`) |
| Flash sektör 1–4 | 0x08020000 | 512 KB | Uygulama |
| Flash sektör 5–7 | 0x080A0000 | 384 KB | Kalıcı depolama |
| DTCM | 0x20000000 | 128 KB | FreeRTOS heap (task stack'leri), MSP |
| AXI SRAM | 0x24000000 | 320 KB | .data/.bss, lwIP heap, HTTP buffer'ları |
| D2 SRAM1/2 | 0x30000000 | 32 KB | ETH DMA descriptor + RX buffer (cache'siz) |
| ITCM | 0x00000000 | 64 KB | Flash yazımı sırasında çalışan kod |

## Varsayılan ağ ayarları

Statik `192.168.1.50/24`, ağ geçidi/DNS `192.168.1.1`, hostname `h723`.
Tarayıcıdan `http://192.168.1.50/` adresine gidin. UART logu: ST-Link VCP, 115200-8N1.

## Klasör yapısı

```
firmware/
  config/   HAL, FreeRTOS, lwIP ayar başlıkları
  core/     saat, MPU/cache, HAL tick (TIM6), fault, FreeRTOS kancaları
  drivers/  ethernetif (LAN8742), RNG, ADC3 sensörleri, reset sebebi
  net/      ağ yöneticisi, HTTP sunucusu ve router
  api/      REST uçları
  sys/      log, heartbeat, monitor (CPU %)
  util/     JSON yazıcı, biçimlendirme
tools/html2c.py   index.html -> build/generated/web_index.h (gzip, MOCK=false)
tests/host/       PC birim testleri
third_party/      git submodule'leri (sabit sürüm)
```
