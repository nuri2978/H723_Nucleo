# NUCLEO-H723ZG Web Konsolu + Lua Script Motoru

STM32H723ZG (Cortex-M7) için FreeRTOS + lwIP tabanlı firmware. Ethernet üzerinden
gzip'li bir web arayüzü (`web/index.html`) ve JSON REST API sunar. PC'de
Web editörüne yazılan Lua script'lerini kart üzerinde doğrudan çalıştırır.

**Özellikler**

- Web arayüzü ve REST API: oturum, RBAC, kullanıcılar, roller, script'ler, ağ
- UART terminali: web ile aynı kullanıcı veritabanını ve yetkileri kullanır
- Lua 5.4 script motoru: editöre yazılan kod derleme adımı olmadan çalışır; pin yöneticisi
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
| `lua` | Gerçek Lua çekirdeği + `lua_api.c` + `lua_periph.c`: tüm örnek script'ler (`script/*.lua`), API'siz sonsuz döngünün durdurulması, satır numaralı hatalar, kilitli pin reddi, bellek sınırı, kapalı dosya/bytecode yükleyicileri; sahte I2C/SPI/UART ile nesne metotları ve veri dönüşümleri; ST verisinden üretilen pin tablosu (PB8 → I2C1 AF4 / I2C4 AF6 vb.) |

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

## 3. Script'ler (Lua)

Script'ler **Lua 5.4** ile doğrudan web arayüzündeki editöre yazılır. Ayrı bir
derleme adımı yoktur: **▶ Çalıştır** kodu önce kaydeder, kart da derleyip
çalıştırır. Sözdizimi hataları satır numarasıyla toast olarak, çalışma anı
hataları ve `print` çıktıları alttaki konsolda görünür.

```lua
-- LD2 (sarı LED) 500 ms'de bir yanıp söner
local led = "PE1"
assert(pin_claim(led))
pin_mode(led, OUTPUT)
while true do
    pin_toggle(led)
    delay_ms(500)
end
```

Örnekler: [`script/led_toggle.lua`](script/led_toggle.lua),
[`script/button_toggle.lua`](script/button_toggle.lua), [`script/blink.lua`](script/blink.lua).

### Fonksiyonlar

Pin `"PB14"` biçiminde ya da `PORT_B, 14` olarak verilebilir.

| Fonksiyon | Açıklama |
|---|---|
| `pin_claim(pin)` | Pini sahiplenir → `true` ya da `false, "sebep"` (kilitli pin / başka sahipte) |
| `pin_mode(pin, mod)` | `INPUT`, `OUTPUT`, `INPUT_PULLUP`, `INPUT_PULLDOWN` |
| `pin_write(pin, v)` | `0`/`1` ya da `false`/`true` (BSRR) |
| `pin_toggle(pin)` | Çıkışı ters çevirir |
| `pin_read(pin)` | `0` ya da `1` (IDR) |
| `pin_release(pin)` | Pini eski yapılandırmasına döndürür |
| `delay_ms(ms)` | Bekler (10 ms dilimlerle; bu sırada Durdur algılanır) |
| `millis()` | Açılıştan beri ms |
| `print(...)` | Web konsoluna yazar |

Standart kütüphaneler: `string`, `table`, `math`, `utf8`, `coroutine`.
Güvenlik için `io`, `os`, `debug`, `package`, `load`, `loadfile`, `dofile` kapalıdır.

### Kurallar

- Claim edilmemiş bir pine erişen script `pin not claimed: PB14` hatasıyla durur.
- Script nasıl biterse bitsin tüm pinler eski yapılandırmalarına döner.
- **Durdur** her API çağrısında ve her 1000 Lua komutunda kontrol edilir; API çağırmayan sonsuz döngüler de durdurulur.
- Script'in belleği **96 KB** ile sınırlıdır. Aşılırsa script `bellek sınırı aşıldı` mesajıyla durur, sistem etkilenmez.
- Kaynak kod en fazla 16 KB, en fazla 8 script saklanır. Aynı anda tek script çalışır.
- Script bir tamsayı döndürürse (`return -1`) konsola `bitti (dönüş -1)` yazılır; negatif değer hata olarak gösterilir.

### Çevre birimleri

Pinleri sen seçersin. Firmware, ST'nin resmi pin veritabanından üretilmiş
tabloya (`firmware/script/pinmap_h723.h`) bakarak seçtiğin pinlere bağlanabilen
çevre birimini (I2C1…5, SPI1…6, USART/UART, TIMx kanalı, ADC kanalı) ve AF
numarasını kendisi bulur. Pinler uyumsuzsa açıklayıcı bir hata verir.

| Fonksiyon | Açıklama |
|---|---|
| `adc_read(pin)` · `adc_mv(pin)` | 0…4095 (12 bit) · milivolt. ADC1 > ADC2 > ADC3 tercih edilir |
| `dac_write(pin, 0..4095)` · `dac_mv(pin, mV)` | Yalnızca PA4 (OUT1) ve PA5 (OUT2) |
| `pwm_start(pin, Hz, duty%)` → timer no | 1 Hz…10 MHz; aynı timer'ın kanalları frekansı paylaşır |
| `pwm_duty(pin, duty%)` · `pwm_stop(pin)` | Doluluk güncelle · durdur |
| `i2c_open(scl, sda [, kHz])` → nesne | 100 ya da 400 kHz; `:write(adr, veri)`, `:read(adr, n)`, `:write_reg(adr, reg, veri)`, `:read_reg(adr, reg, n)`, `:scan()`, `:close()` |
| `spi_open(sck, miso, mosi [, Hz [, mod]])` → nesne, hız | `miso`/`mosi` nil olabilir; `:transfer(veri)`, `:write(veri)`, `:read(n)`, `:close()`; CS'yi `pin_write` ile sür |
| `uart_open(tx, rx [, baud])` → nesne | 8N1, 512 baytlık kesmeli alım; `:write(veri)`, `:read([n [, ms]])`, `:readline([ms])`, `:available()`, `:close()`. USART3 konsola ayrılmıştır |

Veri bayt tablosu (`{0x01, 0xFF}`) ya da metin (`"AT\r\n"`) olabilir; tek
çağrıda en fazla 256 bayt. I2C/SPI okumaları bayt tablosu, UART okumaları metin
döndürür. Veri yolu hataları `nil, "sebep"` döner (ör. `cihaz cevap vermedi (NACK)`).
Script bitince tüm çevre birimleri kapatılır, PWM'ler durur ve pinler eski hâline döner.

Örnekler: [`pwm_fade.lua`](script/pwm_fade.lua), [`adc_read.lua`](script/adc_read.lua),
[`dac_ramp.lua`](script/dac_ramp.lua), [`i2c_scan.lua`](script/i2c_scan.lua),
[`spi_loopback.lua`](script/spi_loopback.lua), [`uart_echo.lua`](script/uart_echo.lua).

Pin tablosunu yeniden üretmek için:

```bash
git clone --depth 1 https://github.com/STMicroelectronics/STM32_open_pin_data.git
python3 tools/gen_pinmap.py STM32_open_pin_data/mcu/STM32H723ZGTx.xml \
    STM32_open_pin_data/mcu/IP/GPIO-STM32H72_gpio_v1_0_Modes.xml firmware/script/pinmap_h723.h
```

### Kilitli pinler

Script'ler **kilitli olanlar dışındaki tüm pinleri** kullanabilir. Kilitli
pinlere hiçbir şekilde erişilemez: ne GPIO olarak ne de I2C/SPI/UART/PWM/ADC/DAC
pini olarak. Liste: [`firmware/config/script_pins.h`](firmware/config/script_pins.h).
Bir pini kilitlemek için `PIN_LOCK(B, 5)` gibi bir satır ekle, kilidi açmak için
satırı sil ve firmware'i yeniden derle.

Varsayılan kilitler (kartın çalışması için gereklidir):

| Pinler | Kullanım |
|---|---|
| PA1 PA2 PA7 PB13 PC1 PC4 PC5 PG11 PG13 | Ethernet RMII |
| PD8 PD9 | ST-Link VCP (konsol, bootloader YMODEM) |
| PA13 PA14 PB3 | SWD/SWO |
| PH0 PH1 PC14 PC15 | HSE / LSE saat |
| PA11 PA12 | USB |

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

### Script motoru: Lua 5.4

İlk tasarımda script'ler PC'de WebAssembly'ye derlenip WAMR ile çalışıyordu.
Editöre yazılan kodun doğrudan çalışması istendiği için kartta yorumlayıcı
gerekti ve Lua seçildi; WAMR ve `.wasm`/`.aot` yükleme kaldırıldı.

- Yalnızca Lua çekirdeği ve güvenli kütüphaneler derlenir (~100 KB flash).
- Kaynak kod flash'tan 256 baytlık parçalarla okunup derlenir; ayrı bir kaynak buffer'ı yoktur.
- Lua belleği newlib `malloc` üzerinden AXI SRAM'deki 128 KB'lık heap'ten gelir; script başına 96 KB sınır muhasebesi `lua_api.c`'dedir. `malloc` task'lar arası kilitlidir.
- C özyineleme derinliği `LUAI_MAXCCALLS = 40` ile sınırlıdır (ScriptTask stack'i 20 KB).
- Hash tohumu donanım RNG'sinden gelir.

---

## 8. Bellek yerleşimi

| Bölge | Adres | Boyut | Kullanım |
|---|---|---|---|
| Flash sektör 0 | 0x08000000 | 128 KB | Bootloader (~15 KB kullanılıyor) |
| Flash sektör 1–4 | 0x08020000 | 512 KB | Uygulama (~300 KB kullanılıyor) |
| Flash sektör 5–7 | 0x080A0000 | 384 KB | FlashDB |
| DTCM | 0x20000000 | 128 KB | FreeRTOS heap 96 KB (task stack'leri), script log halkası, MSP |
| AXI SRAM | 0x24000000 | 320 KB | .data/.bss, lwIP heap, Lua heap'i 128 KB, HTTP buffer'ları |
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
| Heartbeat, ScriptTask | 1 | 0.5 KB / 20 KB |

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
  script/   Lua motoru (ScriptTask), Lua API'si, çevre birimi sürücüleri (periph.c),
            pin tablosu (pinmap_h723.h), script deposu, log halkası
  sys/      log, terminal, storage, saat (RTC+SNTP), monitor, heartbeat, fabrika ayarı
  util/     JSON yazıcı/okuyucu, SHA-256/PBKDF2, biçimlendirme, doğrulama
bootloader/       bootloader (bl_main, bl_hw, ymodem) ve linker script'i
common/           bootloader-uygulama sözleşmesi (app_header.h), CRC32/CRC16
script/           örnek Lua script'leri
tools/html2c.py   index.html -> web_index.h
tools/app_image.py  imaj imzalama (boyut + CRC32), Intel HEX üretme/birleştirme
tools/gen_pinmap.py pin -> çevre birimi tablosu (ST STM32_open_pin_data'dan)
tests/host/       PC birim ve entegrasyon testleri
third_party/      git submodule'leri (sabit sürüm)
```

## 11. Test durumu ve bilinen eksikler

**Doğrulanan**

- `debug`, `release` ve `release-bl` preset'leri uyarısız derleniyor.
- PC testleri geçiyor (bkz. 1. bölüm).
- İmzalı imaj bağımsız olarak doğrulandı: başlık 0x400'de, CRC32 zlib ile eşleşiyor, SP/PC bootloader'ın kontrol aralıklarında. `h723_fw_app.hex` ve `h723_full.hex` objcopy ile geri okunup bin dosyalarıyla birebir karşılaştırıldı.
- Örnek Lua script'leri ve web arayüzünün Scriptler sayfası (mock modunda, gerçek tarayıcıda) denendi.

**Donanımda henüz test edilmeyen**

Bu ortamda kart yoktu. Aşağıdakiler ilk donanım testinde doğrulanmalı:

- Ethernet ve PHY link'i
- Saat ayarları (520/550 MHz)
- ADC kalibrasyonu
- Flash silme/yazma ve FlashDB
- RTC ve SNTP
- Lua script'lerinin kartta çalışması ve 20 KB ScriptTask stack'inin yeterliliği
- ADC/DAC/PWM/I2C/SPI/UART sürücüleri (gerçek cihazlarla)
- PBKDF2 süresi

**Bilinen eksikler**

- Bootloader donanımda henüz test edilmedi: YMODEM gerçek terminal programlarıyla (Tera Term, lrzsz) denenmeli ve sektör silme süreleri ölçülmeli.
