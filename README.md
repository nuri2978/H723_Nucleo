# STM32 Gelişmiş Bootloader: FreeRTOS + Lua + UART Menü

STM32 serileri için **taşınabilir** bir bootloader. Açılışta sistem bilgilerini
yazar ve 30 sn geri sayar. Bu sürede UART'tan bir tuşa basılmazsa flash'taki
**ana uygulamayı** (ayrı bir firmware) başlatır. Tuşa basılırsa kullanıcı girişi
ister ve BIOS tarzı bir menü açar. Menüden şunlar yapılır:

- **Uygulama:** durumunu görme (sürüm, boyut, CRC), başlatma, **YMODEM ile güncelleme**, silme (yetkili kullanıcı + şifre onayı).
- **Script'ler:** Lua 5.4 script'leri yazma (tam ekran editör), YMODEM ile yükleme, çalıştırma ve çıktıyı canlı izleme. Kartta uygulama yoksa **autorun** script'i açılışta çalışır.
- **Görevler, Günlük, Pinler:** FreeRTOS görevleri, sistem günlüğü ve pin haritası, hepsi canlı.
- **Kullanıcılar:** 13 ayrı yetkiyle rol tabanlı erişim (admin / operator / viewer), PBKDF2 ile saklanan şifreler. Yetkisi olmayan sekme ve öğeler hiç gösterilmez.
- **Sistem:** saat, heartbeat LED, yeniden başlatma, fabrika ayarları, komut satırı (CLI).

Bootloader'ın kendisi FreeRTOS üzerinde çalışır. Yönetim yalnızca bir UART
(ST-Link sanal COM portu) üzerinden yapılır. Ağ ya da web arayüzü yoktur.

```
core/   donanımdan bağımsız kod (FreeRTOS, Lua, menü, YMODEM, kullanıcılar, depolama)
port/   donanım katmanı: port.h sözleşmesi + port/<seri>/ uygulaması
          stm32h7/   NUCLEO-H723ZG (hazır)
          stm32/     STM32 HAL ailesi için ortak kod (pin yöneticisi)
examples/  bootloader arkasına yüklenen örnek uygulama (stm32h7_blinky)
tools/     app_image.py (imzalama), ymodem_send.py (PuTTY/MobaXterm için), gen_pinmap.py
```

Hedef seriler: **H7** (hazır), **F4** ve **F7** (port katmanı sırada, bkz. [Yeni seriye port](#10-yeni-bir-seriye-port-etme)).

---

## 1. Flash yerleşimi (STM32H723ZG, 1 MB)

| Adres | Boyut | Sektör | İçerik |
|---|---|---|---|
| `0x08000000` | 256 KB | 0-1 | **Bootloader** (bu proje, ~244 KB) |
| `0x08040000` | 384 KB | 2-4 | **Uygulama** (ana yazılım, YMODEM ile güncellenir) |
| `0x080A0000` | 384 KB | 5-7 | **Depolama**: kullanıcılar, roller, script'ler (FlashDB) |

Değerler `port/stm32h7/port_config.h` dosyasındadır. Depolama alanı önceki
sürümlerle aynı yerdedir: `-e all` kullanılmazsa kullanıcılar ve script'ler korunur.

## 2. Derleme

Gerekenler: `arm-none-eabi-gcc` (13.x), CMake ≥ 3.22, Ninja, Python 3.

```bash
git submodule update --init --recursive
cmake --preset stm32h7
cmake --build build/stm32h7
```

Çıktılar (`build/stm32h7/`):

| Dosya | Ne için |
|---|---|
| `bootloader.hex` | Yalnızca bootloader (0x08000000) |
| `full.hex` | Bootloader + imzalı örnek uygulama: **ilk yükleme** |
| `app_blinky_signed.bin` | Örnek uygulama: menüden **YMODEM ile gönderilir** |

Release derlemesi `-Os -flto` kullanır. Bootloader'ın 256 KB'a sığması için
newlib'in kullanılmayan `strerror` tablosu ve C++ unwind kodu bağlanmaz
(`core/cortexm/syscalls.c`).

### Karta yükleme

```bash
STM32_Programmer_CLI -c port=SWD -w full.hex -v -rst
```

`-e all` **kullanmayın**; kullanıcılar ve script'ler silinir. Hazır derlenmiş
dosyalar [`dist/`](dist/) klasöründedir.

H723 550 MHz'e yalnızca **CPUFREQ_BOOST** option bit'i set iken çıkar; değilse
520 MHz'de çalışır. Bit'i bir kez set etmek için: `STM32_Programmer_CLI -c port=SWD -ob CPUFREQ_BOOST=1`

## 3. Terminal ayarları

ST-Link sanal COM portu: **115200 8N1**, akış kontrolü **yok**, kodlama **UTF-8**,
ekran en az **80x24**. Menü için ANSI renk ve kutu çizgisi desteği gerekir.

| Program | Menü | YMODEM gönderimi |
|---|---|---|
| Tera Term | ✔ | ✔ Dosya > Aktarım > YMODEM > Gönder |
| ExtraPuTTY | ✔ | ✔ File Transfer > Ymodem > Send |
| PuTTY, MobaXterm | ✔ | ✘ yok: [`tools/ymodem_send.py`](tools/ymodem_send.py) kullanın |

PuTTY: Connection > Serial > Flow control `None`; Window > Translation `UTF-8`.

## 4. Açılış akışı

```
Reset
 ├─ RAM'de "JUMP" isteği var ve uygulama geçerli mi? ── evet ─▶ uygulamaya atla
 │      (bootloader önceki açılışta bıraktı; hiçbir çevre birimi başlatılmadan)
 ▼
Bootloader açılır: saat, konsol, depolama, kullanıcılar, Lua motoru, log satırları
 ├─ Uygulama geçersiz ─▶ autorun script'i (varsa) çalışır; geri sayım yok, menüde kalınır
 ├─ "STAY" isteği var ─▶ geri sayım yok, menüde kalınır
 ▼
"Bootloader menüsü için bir tuşa basın... 30 sn"
 ├─ tuşa basılmadı ─▶ "JUMP" isteği yazılır, reset ─▶ uygulama
 ▼
Giriş (60 sn hiçbir şey yazılmazsa geri sayım yeniden başlar)
 ▼
BIOS menüsü
```

- Uygulamaya geçiş **reset üzerinden** yapılır. Böylece uygulama, bootloader'ın açtığı saat, kesme ve çevre birimi ayarlarını devralmaz; kart yeni açılmış gibi başlar.
- Geçişten önce çalışan script durdurulur ve pinleri serbest bırakılır.
- İstek kelimesi, sistem reset'inde içeriği korunan RAM'de durur (H7: SRAM4 `0x38000000`) ve ters kopyasıyla doğrulanır. Güç kesilince kaybolur; o durumda normal açılış olur.
- Uygulama bootloader'a dönmek isterse `BOOT_REQ_STAY` yazıp reset atar (örnek uygulamada `b` tuşu). Bu durumda geri sayım yapılmaz.
- Oturum kapatılırsa (ya da 30 dk işlem yapılmazsa) giriş ekranına dönülür. 60 sn sonra geri sayım yeniden başlar; kart gözetimsiz kalsa da uygulama açılır.
- **Autorun:** script'lerden biri autorun olarak işaretlenebilir. Yalnızca kartta geçerli bir uygulama **yoksa** açılışta çalışır; uygulama yüklenince kendiliğinden devre dışı kalır (işaret korunur, uygulama silinirse yeniden etkinleşir). Önceki açılış hatayla bittiyse (crash kaydı) autorun atlanır.
- Açılışta kullanıcı butonu 5 sn basılı tutulursa kullanıcılar fabrika ayarına döner (`admin` / `admin123`). Script'ler ve uygulama korunur.

## 5. Menü

```
  NUCLEO-H723ZG  ·  Bootloader Menüsü                            admin (admin)
  Ana   Uygulama   Script   Görevler   Günlük   Pinler   Kullanıcı   Sistem
────────────────────────────────────────────────────────┬───────────────────────
 Uygulama (ana yazılım)                                 │ Önce alan silinir,
   Durum         Geçerli                                │ sonra imzalı .bin
   Sürüm         blinky-1.0                             │ YMODEM ile gönderilir
   Boyut / CRC   2212 bayt / A3AD0823                   │ ...
   Flash alanı   0x08040000, 384 KB                     │
 İşlemler                                               │
   Uygulamayı başlat                                    │
   YMODEM ile güncelle                                  │
   Uygulamayı sil                                       │
────────────────────────────────────────────────────────┴───────────────────────
  ←→ Sekme   ↑↓ Seç   Enter Aç   Esc Çıkış   ^L Ekranı yenile
```

**Bütün sayfalar canlıdır.** Her sekmenin kendi yenileme aralığı vardır
(Günlük 250 ms, Pinler 500 ms, diğerleri 1 sn). Satır önbelleği sayesinde
terminale yalnızca değişen satırlar gönderilir; ekran titremez ve UART'ı meşgul
etmez.

| Sekme | İçerik |
|---|---|
| Ana | Bootloader sürümü, işlemci ve saat, uygulama durumu, CPU yükü, sıcaklık, heap, çalışma süresi, reset nedeni, saat, çalışan script |
| Uygulama | Durum, sürüm, boyut/CRC; başlat, YMODEM ile güncelle, sil (her biri ayrı yetki; silmede şifre yeniden sorulur) |
| Script | Script listesi ve autorun durumu; Enter: çalıştır/durdur, düzenle, görüntüle, YMODEM ile güncelle, açıklama, autorun aç/kapat, sil. Yeni script yaz, .lua yükle, çalışan script'i izle, çıktı geçmişi |
| Görevler | FreeRTOS görevleri: durum, öncelik, boş stack, CPU% çubuğu (canlı) |
| Günlük | Sistem log satırları (canlı). Menü açıkken log satırları ekrana basılmaz, burada görünür |
| Pinler | Tüm portların sahiplik haritası (serbest / script / sistem / kilitli) |
| Kullanıcı | Kullanıcı ekle/sil, rol ve şifre değiştir, operator/viewer yetkileri |
| Sistem | Tarih/saat, heartbeat LED, yeniden başlat, fabrika ayarları, komut satırı; şifremi değiştir ve oturumu kapat (herkes) |

Script çalıştırıldığında çıktısı menünün içinde canlı akar: **Ctrl+C / S** durdurur,
**Esc / Q** geri döner (script arka planda sürer; Script > Çalışan script'i izle).

Script editörünün tuşları: oklar, Home/End, PgUp/PgDn ile gezinme; **Ctrl+S**
kaydet + sözdizimi denetimi; **Ctrl+R** (F5) kaydet ve çalıştır; Ctrl+K satırı sil;
Ctrl+G satıra git; Esc çık. Kod yapıştırılabilir (en fazla 16 KB).

### Komut satırı (CLI)

**Sistem > Komut satırına geç** ile açılır. `menu` yazınca menüye dönülür.

| Komut | Açıklama |
|---|---|
| `app [info\|start\|update\|erase] [-y]` | Uygulama durumu / başlat / YMODEM ile güncelle / sil |
| `script list\|show\|new\|edit\|upload\|desc\|autorun\|del\|run\|follow\|stop\|status\|log` | Script yönetimi (`script autorun <ad> on\|off`) |
| `user list\|add\|del\|role\|passwd`, `roles` | Kullanıcı ve rol yönetimi |
| `sysinfo`, `tasks`, `syslog`, `pins` | Tanılama |
| `date [YYYY-MM-DD HH:MM]`, `heartbeat stop\|start` | Ayarlar |
| `passwd`, `whoami`, `logout`, `reboot`, `factory`, `help` | Oturum ve bakım |

### Yetkiler

Her rolün yetkileri **Kullanıcı > Rol yetkileri** ekranında tek tek işaretlenir
(CLI: `roles`). **Yetkisi olmayan sekmeler ve menü öğeleri hiç gösterilmez**;
örneğin `fw_erase` yetkisi olmayan kullanıcı "Uygulamayı sil" satırını görmez.
CLI komutları da aynı yetkileri denetler.

| Yetki | Ne sağlar | Görünen yer | operator | viewer |
|---|---|---|:-:|:-:|
| `dash` | Sistem bilgisi | Ana sekmesi | ✓ | ✓ |
| `script_view` | Script listesi, kodu görüntüleme | Script sekmesi | ✓ | ✓ |
| `script_edit` | Script yazma, yükleme, açıklama, autorun, silme | Script sekmesi | ✓ | |
| `script_run` | Script çalıştırma / durdurma | Script sekmesi | ✓ | |
| `users` | Kullanıcı ekleme/silme, rol ve şifre, rol yetkileri | Kullanıcı sekmesi | | |
| `fw_update` | Uygulamayı YMODEM ile güncelleme | Uygulama sekmesi | | |
| `fw_start` | Uygulamayı başlatma | Uygulama sekmesi | ✓ | |
| `fw_erase` | Uygulamayı silme (şifre yeniden sorulur) | Uygulama sekmesi | | |
| `monitor` | Görevler, günlük, pin haritası | Görevler, Günlük, Pinler | ✓ | ✓ |
| `settings` | Tarih/saat, heartbeat LED | Sistem > Ayarlar | ✓ | |
| `reboot` | Yeniden başlatma | Sistem > Bakım | ✓ | |
| `factory` | Fabrika ayarları | Sistem > Bakım | | |
| `cli` | Komut satırı | Sistem > Oturum | | |

- `admin` her zaman tüm yetkilere sahiptir; değiştirilemez.
- `script_edit` ya da `script_run` verilen role `script_view` kendiliğinden eklenir.
- Uygulama sekmesi `fw_update`, `fw_start` ya da `fw_erase` yetkilerinden biri varsa görünür.
- "Şifremi değiştir" ve "Oturumu kapat" herkese açıktır (Sistem sekmesi).
- **Uygulama silme** iki aşamalıdır: onay kutusu, ardından kullanıcının kendi şifresi. Başarılı ve başarısız denemeler günlüğe kullanıcı adıyla yazılır. Silindikten sonraki açılışta geri sayım yapılmaz ve autorun script'i (varsa) çalışır.
- Eski sürümden gelen rol kayıtları ilk açılışta yeni yetkilere dönüştürülür (eski `firmware` / `users` yetkileri karşılıklarına açılır).

## 6. Uygulama güncelleme (YMODEM)

1. Menüde **Uygulama > YMODEM ile güncelle** (CLI: `app update`). Onaydan sonra uygulama alanı silinir.
2. "İmzalı uygulama .bin dosyasını YMODEM ile gönderin" yazısı gelince 60 sn içinde gönderin:
   - **Tera Term:** Dosya > Aktarım > YMODEM > Gönder → `app_blinky_signed.bin`
   - **ExtraPuTTY:** File Transfer > Ymodem > Send
   - **PuTTY / MobaXterm:** oturumu kapatın (port serbest kalsın), sonra
     ```bash
     pip install pyserial
     python tools/ymodem_send.py COM5 app_blinky_signed.bin
     ```
     Bitince terminali yeniden açıp Enter'a basın.
3. Bloklar doğrudan flash'a yazılır. Bitince boyut, vektör tablosu ve **CRC32** doğrulanır, sonuç ekrana yazılır.

İmzasız ya da yanlış dosya (ör. `.hex`) ilk blokta reddedilir. Aktarım yarıda
kalırsa uygulama geçersiz sayılır ve bootloader menüde kalır, yani yarım imaj
asla başlatılmaz. Aynı yolla `.lua` dosyaları da yüklenebilir (Script > YMODEM ile .lua yükle).

## 7. Kendi uygulamanızı yazmak

Uygulama, bootloader'dan bağımsız sıradan bir firmware'dir (HAL, RTOS ya da
bare-metal olabilir). Bootloader'ın onu tanıması için üç şey gerekir. Örnek:
[`examples/stm32h7_blinky/`](examples/stm32h7_blinky/).

1. **Bağlama adresi:** linker script'te FLASH `ORIGIN = 0x08040000` (`PORT_APP_BASE`), en fazla 384 KB.
2. **Başlık:** vektör tablosundan sonra, imajın **0x400** ofsetinde `app_header_t` ([`core/boot/app_header.h`](core/boot/app_header.h)):
   ```c
   __attribute__((section(".app_header"), used))
   const app_header_t g_app_header = {
       .magic = APP_HEADER_MAGIC, .flags = APP_HDR_FLAG_NO_CRC, .version = "v1.2.3",
   };
   ```
   Linker script'te: `.isr_vector` sonrası `. = ORIGIN(FLASH) + 0x400; KEEP(*(.app_header))`.
3. **İmzalama:** derlemeden sonra boyut ve CRC32 yazılır:
   ```bash
   arm-none-eabi-objcopy -O binary app.elf app.bin
   python3 tools/app_image.py sign app.bin app_signed.bin app_signed.hex 0x08040000
   ```

- `SCB->VTOR` bootloader tarafından ayarlanır. Debugger ile doğrudan yüklemede de çalışması için uygulamanın kendisi de ayarlamalıdır.
- Uygulama reset sonrası temiz durumda başlar (saat HSI; H7'de 64 MHz). Kendi saat ayarını yapmalıdır.
- Bootloader'a dönmek için: `BOOT_FLAG->req = BOOT_REQ_STAY; BOOT_FLAG->req_inv = ~BOOT_REQ_STAY; NVIC_SystemReset();`
- `APP_HDR_FLAG_NO_CRC` bayrağı imzalanmamış (debugger ile yüklenmiş) imajın CRC denetimini atlar. İmzalama aracı bu bayrağı temizler.
- SRAM4'ün ilk 16 baytı (`0x38000000`) bootloader ile ortaktır; uygulama orayı başka amaçla kullanmamalıdır.

## 8. Script'ler (Lua)

Script'ler **Lua 5.4** ile menüdeki tam ekran editörde yazılır (ya da `.lua`
dosyası YMODEM ile yüklenir). Ayrı bir derleme adımı yoktur. **Ctrl+S** kaydedip
sözdizimini denetler (hata varsa o satıra gider), **Ctrl+R** kaydedip çalıştırır.
`print` çıktıları ve hatalar menünün içinde canlı görünür. Script'ler elle
(menüden ya da `script run`) çalıştırılır. Bir script **autorun** olarak
işaretlenirse (Script > script > Autorun: aç, ya da `script autorun <ad> on`)
yalnızca **kartta uygulama yokken** açılışta kendiliğinden başlar. Aynı anda tek
autorun script'i olabilir; yenisi işaretlenince eskisinin işareti kalkar.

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
| `print(...)` | Script çıktısına yazar (menüde canlı, `script log`) |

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
tabloya (`port/stm32h7/pinmap_h723.h`) bakarak seçtiğin pinlere bağlanabilen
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
    STM32_open_pin_data/mcu/IP/GPIO-STM32H72_gpio_v1_0_Modes.xml port/stm32h7/pinmap_h723.h
```

### Kilitli pinler

Script'ler **kilitli olanlar dışındaki tüm pinleri** kullanabilir. Kilitli
pinlere hiçbir şekilde erişilemez: ne GPIO olarak ne de I2C/SPI/UART/PWM/ADC/DAC
pini olarak. Liste: [`port/stm32h7/script_pins.h`](port/stm32h7/script_pins.h).
Bir pini kilitlemek için `PIN_LOCK(B, 5)` gibi bir satır ekle, kilidi açmak için
satırı sil ve firmware'i yeniden derle.

Varsayılan kilitler (kartın çalışması için gereklidir):

| Pinler | Kullanım |
|---|---|
| PA1 PA2 PA7 PB13 PC1 PC4 PC5 PG11 PG13 | Ethernet RMII (kartta PHY'ye bağlı) |
| PD8 PD9 | ST-Link VCP (konsol, YMODEM) |
| PA13 PA14 PB3 | SWD/SWO |
| PH0 PH1 PC14 PC15 | HSE / LSE saat |
| PA11 PA12 | USB |

LD1 (PB0) heartbeat tarafından kullanılır. Script'in bu pini alabilmesi için
önce **Sistem > Heartbeat LED** kapatılmalıdır (CLI: `heartbeat stop`).

---

## 9. Mimari

### Katmanlar

`core/` hiçbir HAL ya da cihaz başlığı içermez. Donanıma yalnızca üç başlık
üzerinden ulaşır:

| Başlık | İçerik |
|---|---|
| [`port/port.h`](port/port.h) | Sözleşme: sistem (init, saat, çevrim sayacı, reset, reset nedeni, UID), konsol UART, flash silme/yazma, uygulamaya atlama, RNG, RTC, sensörler, LED'ler, buton |
| `port_config.h` | Porta özgü sabitler: flash yerleşimi, yazma birimi, boot bayrağı adresi, heap boyutu, kart pinleri |
| `port_cmsis.h` | CMSIS cihaz başlığı (yalnızca Cortex-M çekirdek register'ları için: hata işleyici) |

Ayrıca port, Lua çevre birimi sürücüsünü (`script/periph.h`: ADC, DAC, PWM, I2C,
SPI, UART) ve pin yöneticisini (`gpio/pin_manager.h`, STM32 HAL ailesi için
`port/stm32/` ortak) sağlar.

### Görevler

| Görev | Öncelik | İş |
|---|---|---|
| Storage | 4 | Tüm flash yazmaları sıraya alınır (FlashDB) |
| Console | 2 | Geri sayım, giriş, menü, CLI, YMODEM |
| Monitor | 2 | 1 sn'de bir CPU% ve sensör örneği (menü bunu okur) |
| ScriptTask | 1 | Lua script'i (20 KB stack, 96 KB bellek sınırı) |
| Heartbeat | 1 | LD1 1 Hz |

### Bellek (H7)

| Bölge | Boyut | Kullanım |
|---|---|---|
| ITCM | 64 KB | Flash silme/yazma kodu (flash meşgulken çalışabilmesi için) |
| DTCM | 128 KB | FreeRTOS heap (96 KB, task stack'leri), MSP, RAM vektör tablosu |
| AXI SRAM | 320 KB | .data/.bss, newlib heap 128 KB (Lua) |
| SRAM4 | 16 KB | Boot isteği + hata kaydı (reset'te korunur) |

### Tek bankalı flash

H723 tek bankalıdır; silme/yazma sırasında flash'tan okuma bekletilir. Bu yüzden
silme/yazma döngüsü ITCM'den, kesmeler kapalıyken çalışır. Geçen süre çevrim
sayacıyla ölçülüp RTOS ve HAL tick'lerine eklenir. Bootloader kendi alanına
(ilk 256 KB) asla yazmaz; flash sürücüsü bunu reddeder.

### Şifreler

PBKDF2-HMAC-SHA256 kullanılır; kullanıcı başına 16 baytlık RNG salt vardır.
Karşılaştırma sabit zamanlıdır. Hatalı girişlerde bekleme süresi artar.

## 10. Yeni bir seriye port etme

`port/stm32h7/` dizinini örnek alarak `port/<seri>/` oluşturun:

| Dosya | İçerik |
|---|---|
| `cpu.cmake` | `MCU_FLAGS` (ör. F4: `-mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard`) |
| `port.cmake` | `mcu_common` (tanımlar + include), `stm32_hal` kütüphanesi, `PORT_SRCS`, `PORT_STARTUP`, `PORT_LINKER`, `PORT_FREERTOS_ARCH` (F4: `ARM_CM4F`, F7: `ARM_CM7/r0p1`) |
| `port_config.h` | Flash yerleşimi (bootloader 256 KB'a sığmalı), `PORT_FLASH_WRITE_UNIT`, `PORT_BOOT_FLAG_ADDR` (reset'te korunan RAM; F4/F7'de linker'da `.noinit` ayrılır), `PORT_RTOS_HEAP_SIZE`, `PORT_FAST_BSS` (F4: CCM), kart pinleri |
| `port_cmsis.h`, `port_hal.h` | `stm32f4xx.h`, `stm32f4xx_hal.h` |
| `port_<seri>.c` | `port.h` fonksiyonları |
| `periph.c`, `pinmap_*.h`, `script_pins.h` | Lua çevre birimleri, pin tablosu (`tools/gen_pinmap.py`), kilitli pinler |
| `<mcu>.ld` | Linker script (bootloader alanı) |

Sonra `cmake -DPORT=<seri> ...` ile derleyin. `core/` dosyalarında değişiklik gerekmez.

| Seri | Durum | Not |
|---|---|---|
| STM32H7 | ✔ hazır (NUCLEO-H723ZG) | |
| STM32F4 | sırada | 16/64/128 KB karışık sektörler; flash yazımı RAM'den, F4'te ITCM yok |
| STM32F7 | sırada | Cortex-M7 r0p1, ITCM/DTCM var |

## 11. Testler

```bash
cmake -S tests/host -B build/host -G Ninja
cmake --build build/host && ctest --test-dir build/host --output-on-failure
```

| Test | Kapsam |
|---|---|
| `util` | JSON yazıcı/okuyucu, biçimlendirme, zaman dönüşümü |
| `crypto` | SHA-256, HMAC, PBKDF2 test vektörleri |
| `ymodem` | YMODEM alıcısı: bozuk blokta NAK, çift EOT, boyut reddi, zaman aşımı; CRC vektörleri |
| `ymodem_send` | `tools/ymodem_send.py` göndericisi bootloader'ın C alıcısına karşı (1 B … 40 KB) |
| `lua` | Gerçek Lua çekirdeği + API: örnek script'ler, durdurma, bellek sınırı, kilitli pinler, sahte I2C/SPI/UART |

## 12. Durum

- Bootloader H7 için derleniyor (244 KB / 256 KB). Host testleri geçiyor.
- Menü sayfaları ve editör PC'de bir terminal emülatörüyle (pyte) denendi.
- İmzalama aracının CRC'si ile bootloader'ın CRC denetimi aynı sonucu veriyor.
- **Kartta henüz test edilmedi:** reset üzerinden uygulamaya geçiş, YMODEM ile flash'a yazma, örnek uygulama.
