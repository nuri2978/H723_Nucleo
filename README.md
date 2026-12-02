# NUCLEO-H723ZG Web Konsolu + WASM Script Motoru

STM32H723ZG (Cortex-M7) için FreeRTOS + lwIP tabanlı firmware. Ethernet üzerinden
gzip'li bir web arayüzü (`web/index.html`) ve JSON REST API sunar. PC'de
WebAssembly'ye derlenen script'leri (WAMR) kart üzerinde çalıştırır.

**Özellikler**

- Web arayüzü ve REST API: oturum, RBAC, kullanıcılar, roller, script'ler, ağ
- UART terminali: web ile aynı kullanıcı veritabanını ve yetkileri kullanır
- WASM script motoru: `.wasm` (interpreter) ve `.aot` (native) modüller, pin yöneticisi
- Kalıcı depolama: dahili flash'ta FlashDB KVDB
- Güvenli ağ ayarı uygulama (60 sn rollback) ve DHCP yedeği
- B1 butonu ile fabrika ayarlarına dönüş

Varsayılan giriş: **`admin` / `admin123`** (ilk girişten sonra değiştirin).
Varsayılan adres: **`http://192.168.10.50/`**

---

## 1. Derleme

### Gerekenler

| Araç | Sürüm | Not |
|---|---|---|
| arm-none-eabi-gcc | 12+ | 13.2 ile test edildi |
| CMake | 3.22+ | |
| Ninja | herhangi | |
| Python | 3.8+ | `tools/html2c.py` |
| clang + wasm-ld | 15+ | yalnızca script derlemek için (18 ile test edildi) |
| wamrc | WAMR 2.4.4 | yalnızca `.aot` üretmek için (isteğe bağlı) |

### Adımlar

```bash
git clone --recursive https://github.com/nuri2978/H723_Nucleo.git
cd H723_Nucleo
git submodule update --init --recursive   # --recursive unutulduysa

cmake --preset release
cmake --build --preset release
```

Çıktılar `build/release/` altında: `h723_fw.elf`, `h723_fw.bin`, `h723_fw.hex`, `h723_fw.map`.

| Preset | Açıklama |
|---|---|
| `debug` | `-Og -g3`, uygulama 0x08000000 |
| `release` | `-O2`, uygulama 0x08000000 |
| `release-bl` | `-O2`, uygulama bootloader arkasında (0x08020000) + imzalı imaj ve birleşik HEX |

Build sırasında `web/index.html`, `tools/html2c.py` ile gzip'lenip
`build/<preset>/generated/web_index.h` dosyasına çevrilir (`add_custom_command`).
`const MOCK = true` otomatik olarak `false` yapılır ve içerikten bir ETag üretilir.

### Karta yükleme

Bootloader'sız (`debug` / `release`):

```bash
STM32_Programmer_CLI -c port=SWD -w build/release/h723_fw.hex -v -rst
```

Bootloader'lı (`release-bl`), ilk kez ST-Link ile:

```bash
STM32_Programmer_CLI -c port=SWD -w build/release-bl/h723_full.hex -v -rst
```

Sonraki güncellemeler UART üzerinden YMODEM ile yapılabilir (bkz. 2. bölüm).

UART logu ve terminal: ST-Link VCP, **115200-8N1**.

### 550 MHz

H723 550 MHz'e yalnızca **CPUFREQ_BOOST** option bit'i set iken çıkabilir. Bit set
değilse firmware 520 MHz'de çalışır (açılış logunda yazar). Bit'i bir kez set etmek için:

```bash
STM32_Programmer_CLI -c port=SWD -ob CPUFREQ_BOOST=1
```

### PC birim testleri

```bash
cmake -S tests/host -B build/host -G Ninja
cmake --build build/host && ctest --test-dir build/host --output-on-failure
```

| Test | Kapsam |
|---|---|
| `util` | JSON yazıcı/okuyucu, IP/MAC biçimleri, zaman dönüşümü, ağ doğrulama kuralları |
| `crypto` | SHA-256 (FIPS), HMAC (RFC 4231), PBKDF2-HMAC-SHA256 test vektörleri |
| `ymodem` | YMODEM alıcısı tepkisel bir gönderici simülatörüyle: bozuk blokta NAK ve yeniden gönderim, çift EOT, boyut reddi, zaman aşımı; CRC-32/CRC-16 vektörleri |
| `script` | PC'de WAMR + `script_natives.c` + gerçek `.wasm` modüller: pin claim/izin listesi, "pin not claimed", "stopped", dönüş değeri, 64 KB bellek sınırı |

---

## 2. Bootloader ve YMODEM güncelleme

Bootloader sektör 0'da (128 KB) çalışır. RTOS kullanmaz, saat HSI 64 MHz'dir ve
ST-Link VCP (USART3, 115200-8N1) üzerinden konuşur. Yaklaşık 15 KB yer kaplar.

### Açılış kararı

| Durum | Davranış |
|---|---|
| Uygulamada `update` komutu verildi (SRAM4 bayrağı) | Menü |
| Uygulama imajı geçersiz (başlık, CRC, SP/PC) | Menü |
| Açılışta 500 ms içinde `u` tuşuna basıldı (kurtarma) | Menü |
| Diğer durumlar | Uygulama başlatılır |

Menüde şu tuşlar kullanılır:

| Tuş | İşlev |
|---|---|
| `y` | YMODEM ile yükle |
| `b` | Uygulamayı başlat |
| `i` | Bilgi |
| `r` | Reset |

### Güncelleme adımları

1. Terminalde admin olarak giriş yapın ve `update` yazın. Kart bootloader'a geçer.
2. Menüde `y` tuşuna basın. Bootloader `C` karakterleri göndermeye başlar.
3. `build/release-bl/h723_fw_app.bin` dosyasını YMODEM ile gönderin:
   - Tera Term: *File → Transfer → YMODEM → Send*
   - Linux (lrzsz): `sb h723_fw_app.bin < /dev/ttyACM0 > /dev/ttyACM0`
4. Aktarım bitince imaj doğrulanır ve uygulama başlatılır.

### İmaj bütünlüğü

- `tools/app_image.py`, imajın 0x400 ofsetindeki başlığa (`common/app_header.h`) boyut ve CRC32 yazar.
- Bootloader her açılışta CRC'yi kontrol eder. Yarım kalan bir yükleme CRC'den geçmez; uygulama başlatılmaz ve menü açılır.
- Debugger ile doğrudan yüklenen (imzasız) ELF'lerde başlıkta `NO_CRC` bayrağı vardır. Bootloader bu durumda yalnızca başlık ve vektörleri kontrol eder.

### Flash koruması

- Bootloader yalnızca sektör 1–4'ü (uygulama) siler.
- Sektörler veri geldikçe silinir. Böylece her ACK gecikmesi tek bir sektör silme süresiyle sınırlı kalır.
- Sektör 0 (bootloader) ve sektör 5–7 (FlashDB: kullanıcılar, ayarlar, script'ler) hiç silinmez. Güncelleme ayarları korur.

---

## 3. Script'ler

Script'ler C (ya da Rust/AssemblyScript) ile yazılır ve **PC'de** derlenir.
API: [`script/h723.h`](script/h723.h). Örnek: [`script/blink.c`](script/blink.c).

```bash
cd script
./build.sh blink.c      # -> blink.wasm (wamrc PATH'teyse blink.aot da üretilir)
```

Ardından web arayüzünde **Scriptler → .wasm / .aot yükle → Kaydet → Çalıştır**.

### Kurallar

- Giriş noktası: `__attribute__((export_name("run"))) int32_t run(void)`. 0 normal bitiş, negatif değer hata demektir.
- Modül en fazla **32 KB** olabilir, linear memory en fazla **64 KB** (1 sayfa). `build.sh` bunu ayarlar.
- libc yoktur. Yalnızca aşağıdaki host fonksiyonları kullanılabilir.

| Fonksiyon | İmza | Açıklama |
|---|---|---|
| `pin_claim(port,pin)` | `(ii)i` | 0 ok, -1 geçersiz, -2 izin listesinde değil, -3 meşgul |
| `pin_mode(port,pin,mode)` | `(iii)i` | 0 giriş, 1 çıkış PP, 2 giriş pull-up, 3 giriş pull-down |
| `pin_write(port,pin,val)` | `(iii)` | BSRR ile yazar |
| `pin_read(port,pin)` | `(ii)i` | IDR'den okur |
| `pin_release(port,pin)` | `(ii)` | Pini eski yapılandırmasına döndürür |
| `delay_ms(ms)` | `(i)` | 10 ms dilimlerle bekler, bu sırada durdurma isteğini kontrol eder |
| `log_str(s)` | `($)` | Web konsoluna bir satır yazar |

Port numaraları: 0=A, 1=B, …, 7=H. Claim edilmemiş bir pine erişen script
`pin not claimed` exception'ıyla durdurulur. Script nasıl biterse bitsin tüm
pinleri eski yapılandırmalarına döner.

**Durdurma kooperatiftir.** Her host çağrısında `stop` bayrağı kontrol edilir.
Hiç host fonksiyonu çağırmayan bir sonsuz döngü durdurulamaz; ScriptTask en
düşük öncelikte çalıştığı için sistemi kilitlemez, ama yeni bir script başlatmak
için kartın yeniden başlatılması gerekir.

### AOT (`wamrc`)

`wamrc`, WAMR deposundaki `wamr-compiler` dizininden derlenir (LLVM gerekir;
bkz. WAMR belgeleri). Firmware **hard-float ABI** ile derlendiği için AOT
modülleri `--target-abi=eabihf` ile üretilmelidir:

```bash
wamrc --target=thumbv7em --cpu=cortex-m7 --target-abi=eabihf -o blink.aot blink.wasm
```

### Pin izin listesi

`firmware/gpio/pin_manager.h` → `SCRIPT_ALLOWED_PINS`. Aşağıdaki pinler listede
**asla** yer almaz:

| Pinler | Kullanım |
|---|---|
| PA1 PA2 PA7 PB13 PC1 PC4 PC5 PG11 PG13 | Ethernet RMII |
| PD8 PD9 | ST-Link VCP |
| PA13 PA14 PB3 | SWD/SWO |
| PA11 PA12 | USB/DFU |
| PC14 PC15 | LSE |
| PH0 PH1 | HSE |

LD1 (PB0) heartbeat tarafından kullanılır. Script'in bu pini alabilmesi için
önce terminalde `heartbeat stop` çalıştırılmalıdır.

---

## 4. REST API

Tüm uçlar `index.html` içindeki `real` nesnesiyle birebir aynıdır. Kimlik
doğrulama `Authorization: Bearer <token>` başlığıyla yapılır. Token, RNG
periferinden üretilen 128 bitlik bir değerdir; 30 dk işlem yapılmazsa oturum
sona erer. Hata durumunda yanıt `{"error":"Türkçe mesaj"}` biçimindedir.

| Durum | Anlamı |
|---|---|
| 401 | Token geçersiz ya da süresi dolmuş. Arayüz login ekranına döner. |
| 403 `Yetki yok` | Oturumun bu uca yetkisi yok. |
| 403 (login) | Kullanıcı adı ya da şifre hatalı. 401 kullanılmaz, çünkü arayüz 401'i "oturum sona erdi" olarak yorumluyor. |
| 429 (login) | Art arda 5 hatalı denemeden sonra IP başına artan bekleme: 5 sn, 10 sn, … en fazla 15 dk. |

| Metot | Yol | Yetki |
|---|---|---|
| POST | /api/login | – |
| POST | /api/logout, /api/password | oturum |
| GET | /api/health, /api/tasks | dash |
| GET | /api/scripts, /api/scripts/{id}, /api/script/status | script_view |
| POST/PUT/DELETE | /api/scripts, /api/scripts/{id}/bin, /api/scripts/{id} | script_edit |
| POST | /api/script/run, /api/script/stop | script_run |
| GET/POST/PUT/DELETE | /api/users, /api/users/{name}, /api/roles | users |
| GET/PUT | /api/net | net |

`GET /` gzip'li sayfayı `ETag` ile döner. `If-None-Match` eşleşirse 304 döner.

---

## 5. UART terminali

Terminal giriş ister ve komutları kullanıcının rol yetkilerine göre filtreler.

| Komut | Yetki |
|---|---|
| `help`, `whoami`, `logout`, `passwd` | oturum |
| `sysinfo`, `tasks` | dash |
| `heartbeat stop\|start` | script_run |
| `script list\|run <id\|ad>\|stop\|status` | script_view (run/stop için motor ayrıca denetler) |
| `net` | net |
| `users`, `reboot` | users |
| `update` (bootloader'a geç) | users |

---

## 6. Ağ

- **Modlar:** DHCP ya da statik. Hostname ayarlanabilir.
- **DHCP yedeği:** 10 sn içinde kira alınamazsa kayıtlı statik adrese geçilir. DHCP, bir sonraki uygulamaya ya da yeniden başlatmaya kadar durur.
- **Güvenli uygula:** Yanıt hemen gönderilir, ayar ~500 ms sonra uygulanır. 60 sn içinde yeni adrese başarılı bir `POST /api/login` gelirse ayar kalıcı olarak kaydedilir; gelmezse eski ayara dönülür.
- **Fabrika ayarı:** B1 açılışta 5 sn basılı tutulursa (bu sırada LD2 yanıp söner) ağ ayarları, kullanıcılar ve roller varsayılana döner. Script'ler silinmez.

---

## 7. Tasarım kararları

### HTTP: netconn API

Netconn sıralı (bloklayan) kod yazmaya izin verir. 32 KB'lık modül yüklemesi
doğrudan okunur, raw API'deki callback durum makinesine gerek kalmaz.

- Bir dinleyici task'ı ve 2 worker task'ı vardır. Arayüz `health` ve `tasks` uçlarını paralel çağırıyor.
- Tüm yanıtlar `Connection: close` ile gönderilir.
- JSON gövdeleri 1460 baytlık bir buffer üzerinden akış olarak yazılır. Bu yüzden büyük yanıtlar (ör. script kaynağı) için büyük buffer gerekmez.
- Gövdeli istekler tek bir paylaşımlı 40 KB'lık buffer'ı mutex ile kullanır.

### Depolama: LittleFS yerine FlashDB

H723'te silme birimi 128 KB'lık sektördür. LittleFS'te her dizin en az 2 blok,
1 KB'tan büyük her dosya en az 1 blok kaplar. 3 sektörde `/cfg` ve `/scripts`
dizinleri bile sığmaz. Bu yüzden **FlashDB KVDB** kullanıldı:

- Sektörler dönüşümlü kullanılır (wear-leveling) ve çöp toplama yapılır.
- Yazma birimi 256 bit, yani H7'nin ECC flash kelimesi.
- Anahtarlar dosya yolu gibi adlandırılır:

| Anahtar | İçerik |
|---|---|
| `cfg/net.json` | Ağ ayarı |
| `cfg/users.bin` | Hash + salt + rol + son giriş |
| `cfg/roles.json` | Rol yetkileri |
| `scripts/<id>.meta` | Script meta verisi |
| `scripts/<id>.src` | Kaynak kod |
| `scripts/<id>.bin` | Derlenmiş modül |

### Tek bankalı flash

H723 tek bankalıdır. Silme ve yazma sırasında flash'tan okuma (kod dahil) bekletilir.

- Silme/yazma döngüsü **ITCM'den**, kesmeler kapalıyken çalışır (`flash_onchip.c`).
- İşlem süresi DWT ile ölçülür ve `xTaskCatchUpTicks` ile RTOS tick'ine, `uwTick` ile HAL tick'ine geri eklenir.
- ETH DMA bu sürede D2 SRAM'deki RX descriptor'larına yazmaya devam eder. Descriptor'lar dolarsa çerçeveler düşer; TCP bunları yeniden gönderir.
- Sektör silme saniyeler sürebilir ama nadiren olur (FlashDB çöp toplaması).
- Tüm yazmalar tek bir **Storage** task'ında sıraya alınır.

### Şifreler

- PBKDF2-HMAC-SHA256 kullanılır: 30 000 iterasyon, kullanıcı başına 16 bayt RNG salt.
- İterasyon sayısı kayıtla birlikte saklanır.
- Açılışta gerçek süre ölçülüp loglanır (`userdb: PBKDF2 30000 iterasyon ~N ms`). Hedef 100–300 ms; gerekirse `PBKDF2_ITERATIONS` değeriyle ayarlayın.
- Karşılaştırma sabit zamanlıdır. Kullanıcı yoksa da PBKDF2 çalışır, böylece kullanıcı adı yanıt süresinden tahmin edilemez.

### WAMR

- Sürüm 2.4.4: interpreter + fast interpreter + AOT. libc-builtin ve WASI kapalı.
- Kendi FreeRTOS platform katmanı: `port/wamr/`.
- Hedef `THUMBV7EM_VFP`. Prompttaki `THUMBV7EM` ile aynı mimari; firmware hard-float derlendiği için VFP çağrı kuralı gerekiyor.
- 128 KB'lık havuz ve 32 KB'lık modül buffer'ı AXI SRAM'de durur. AOT kodu da buradan çalışır; yüklemeden sonra I-cache geçersiz kılınır.
- WAMR'ın "shrunk memory" özelliği sayfa boyutunu değiştirebildiği için 64 KB sınırı bayt olarak denetlenir.

---

## 8. Bellek yerleşimi

| Bölge | Adres | Boyut | Kullanım |
|---|---|---|---|
| Flash sektör 0 | 0x08000000 | 128 KB | Bootloader (~15 KB kullanılıyor) |
| Flash sektör 1–4 | 0x08020000 | 512 KB | Uygulama (~300 KB kullanılıyor) |
| Flash sektör 5–7 | 0x080A0000 | 384 KB | FlashDB |
| DTCM | 0x20000000 | 128 KB | FreeRTOS heap 96 KB (task stack'leri), script log halkası, MSP |
| AXI SRAM | 0x24000000 | 320 KB | .data/.bss, lwIP heap, WAMR havuzu 128 KB, modül buffer'ı 32 KB, HTTP buffer'ları |
| D2 SRAM1/2 | 0x30000000 | 32 KB | ETH DMA descriptor + RX buffer (MPU ile cache'siz) |
| ITCM | 0x00000000 | 64 KB | Flash sürücüsünün kritik döngüleri |
| SRAM4 | 0x38000000 | 8 B | Bootloader güncelleme bayrağı (reset'te korunur) |

> DTCM'e ETH DMA erişemez. Bu yüzden ağa giden veriler her zaman
> `NETCONN_COPY` ile lwIP heap'ine (AXI) kopyalanır.

## 9. Task'lar

| Task | Öncelik | Stack |
|---|---|---|
| Tmr Svc, EthIf | 6 | 2 KB |
| tcpip_thread | 5 | 4 KB |
| Storage, AppInit (geçici) | 4 | 4 KB / 5 KB |
| HttpServer, HttpWrk0/1, NetMgr | 3 | 2 KB / 8 KB / 2 KB |
| Console, Monitor | 2 | 6 KB / 2 KB |
| Heartbeat, ScriptTask | 1 | 0.5 KB / 16 KB |

## 10. Klasör yapısı

```
firmware/
  config/   HAL, FreeRTOS, lwIP, FlashDB/FAL ayar başlıkları
  core/     saat, MPU/cache, HAL tick (TIM6), fault, FreeRTOS kancaları, syscalls
  drivers/  ethernetif (LAN8742), flash (ITCM), RNG, ADC3 sensörleri, reset sebebi
  net/      ağ yöneticisi, HTTP sunucusu ve router
  api/      REST uçları
  auth/     kullanıcı DB, oturumlar, yetkiler, brute-force koruması
  gpio/     pin yöneticisi
  script/   WAMR motoru (ScriptTask), host fonksiyonları, script deposu, log halkası
  sys/      log, terminal, storage, saat (RTC+SNTP), monitor, heartbeat, fabrika ayarı
  util/     JSON yazıcı/okuyucu, SHA-256/PBKDF2, biçimlendirme, doğrulama
bootloader/       bootloader (bl_main, bl_hw, ymodem) ve linker script'i
common/           bootloader-uygulama sözleşmesi (app_header.h), CRC32/CRC16
port/wamr/        WAMR FreeRTOS platform katmanı ve vmlib CMake hedefi
script/           script API başlığı, blink.c, build.sh
tools/html2c.py   index.html -> web_index.h
tools/app_image.py  imaj imzalama (boyut + CRC32), Intel HEX üretme/birleştirme
tests/host/       PC birim ve entegrasyon testleri
third_party/      git submodule'leri (sabit sürüm)
```

## 11. Test durumu ve bilinen eksikler

**Doğrulanan**

- `debug`, `release` ve `release-bl` preset'leri uyarısız derleniyor.
- PC testleri geçiyor (bkz. 1. bölüm).
- İmzalı imaj bağımsız olarak doğrulandı: başlık 0x400'de, CRC32 zlib ile eşleşiyor, SP/PC bootloader'ın kontrol aralıklarında. `h723_fw_app.hex` ve `h723_full.hex` objcopy ile geri okunup bin dosyalarıyla birebir karşılaştırıldı.
- `blink.c`, clang 18 ile wasm32'ye derlenip WAMR'da çalıştırıldı.

**Donanımda henüz test edilmeyen**

Bu ortamda kart yoktu. Aşağıdakiler ilk donanım testinde doğrulanmalı:

- Ethernet ve PHY link'i
- Saat ayarları (520/550 MHz)
- ADC kalibrasyonu
- Flash silme/yazma ve FlashDB
- RTC ve SNTP
- AOT modül çalıştırma
- PBKDF2 süresi

**Bilinen eksikler**

- Bootloader donanımda henüz test edilmedi: YMODEM gerçek terminal programlarıyla (Tera Term, lrzsz) denenmeli ve sektör silme süreleri ölçülmeli.
