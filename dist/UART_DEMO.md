# UART terminal demosu (Ethernet/web yok)

Bu derleme, Ethernet'i olmayan bir kartta (ör. STM32F407 + UART TTL) sistemin
nasıl çalışacağını göstermek için NUCLEO-H723ZG üzerinde hazırlanmış bir demodur.
Web arayüzü, HTTP/REST ve ağ yığını derlenmez. Tüm yönetim ST-Link'in sanal COM
portu (USART3) üzerinden terminalden yapılır.

## Yükleme

Dosya: `dist/h723_uart_demo.hex` (bootloader'sız, 0x08000000)

```
STM32_Programmer_CLI -c port=SWD -w h723_uart_demo.hex -v -rst
```

- `-e all` **kullanmayın**. Böylece kullanıcılar ve web'de yazdığınız script'ler
  (flash sektör 5-7) korunur ve terminalde aynen görünür.
- Normal (web'li) firmware'e dönmek için `h723_full.hex` dosyasını tekrar yükleyin.

## Terminal ayarları

ST-Link sanal COM portu: **115200 8N1**, akış kontrolü **yok** (XON/XOFF açıksa Ctrl+S çalışmaz).

- Tera Term (önerilen):
  - Ayarlar > Terminal: boyut **80x24** (ya da daha büyük), Yeni satır Alma `AUTO`, Gönderme `CR`, Yerel yankı kapalı, kodlama **UTF-8**.
  - Ayarlar > Seri port: Akış kontrolü `none`.
- PuTTY de olur (Connection > Serial > Flow control: None; Window > Translation: UTF-8). Ancak YMODEM için Tera Term ya da ExtraPuTTY gerekir.

Menü, renkler ve kutu çizgileri için ANSI ve UTF-8 desteği gerekir (Tera Term ve PuTTY'de vardır).

## BIOS tarzı menü

Açılışta sistem bilgileri yine akar. Giriş yapınca tam ekran menü açılır:

```
  H723 Nucleo  ·  UART Yönetim Menüsü                      admin (admin)
  Ana   Script'ler   Pinler   Kullanıcılar   Sistem   Çıkış
───────────────────────────────────────────────────────┬────────────────────────
 Sistem bilgisi                                         │ Sistem bilgisi
   Firmware      v0.1.0 (2026-12-02), UART demo         │ saniyede bir
   İşlemci       STM32H723ZG @ 550 MHz                  │ güncellenir.
   CPU yükü      %3.2                                   │
   ...
───────────────────────────────────────────────────────┴────────────────────────
  ←→ Sekme   ↑↓ Seç   Enter Aç   Esc Çıkış   ^L Ekranı yenile
```

| Tuş | İşlev |
|---|---|
| ← → (veya Tab) | Sekme değiştir |
| ↑ ↓ | Öğe seç (sağda öğenin açıklaması görünür) |
| Enter | Aç / çalıştır |
| Esc | Pencereyi kapat; ana ekranda oturumu kapat |
| Ctrl+L | Ekran bozulursa yeniden çiz |

**Sekmeler**

- **Ana:** firmware, işlemci, CPU yükü, sıcaklık, bellek, çalışma süresi, reset nedeni, saat, çalışan script. Bilgiler saniyede bir güncellenir.
- **Script'ler:** liste; script'in üzerinde Enter'a basınca şu işlemler açılır: Çalıştır/Durdur, Düzenle (editör), Kodu görüntüle, YMODEM ile güncelle, Açıklama, Autorun, Sil.
  - Ayrıca: Yeni script yaz, YMODEM ile .lua yükle, Çalışan script'i izle/durdur, Çıktı geçmişi.
- **Pinler:** tüm portların anlık haritası (serbest / script / sistem / kilitli).
- **Kullanıcılar:** kullanıcı ekle/sil, rol ve şifre değiştir, operator/viewer rol yetkileri (işaretli liste), kendi şifren.
- **Sistem:** tarih/saat, heartbeat LED, görev listesi, sistem günlüğü, yeniden başlat, fabrika ayarları.
- **Çıkış:** oturumu kapat ya da klasik komut satırına geç (menüye dönmek için `menu`).

Menü açıkken sistem log satırları ekrana basılmaz (görüntüyü bozmasın diye); **Sistem > Sistem günlüğü**'nde görülür.

## Script editörü

**Script'ler > Yeni script yaz** ya da bir script'in üzerinde **Düzenle** tam ekran editörü açar:

| Tuş | İşlev |
|---|---|
| Oklar, Home/End, PgUp/PgDn | Gezinme |
| Enter | Yeni satır (önceki satırın girintisi korunur) |
| Tab | 4 boşluk |
| Backspace / Del | Sil |
| **Ctrl+S** (veya Ctrl+O) | Kaydet + sözdizimi kontrolü (hata varsa satırına gider) |
| **Ctrl+R** (veya F5) | Kaydet ve çalıştır; çıktı canlı görünür, bitince editöre dönülür |
| Ctrl+K | Satırı sil |
| Ctrl+G | Satıra git |
| Esc (veya Ctrl+X) | Çık (kaydedilmemişse sorar) |

Kod yapıştırılabilir (en fazla 16 KB). Yapıştırmada girinti iki katına çıkmaz.

## Giriş

```
H723 UART terminali (demo) - giriş: admin
Şifre: ********          (varsayılan admin123)
Hoş geldin admin (admin). Komutlar için 'help'.
admin@h723>
```

## Komut satırı (CLI)

Menüdeki **Çıkış > Komut satırına geç** ile eski komut satırı kullanılabilir. `menu` yazınca menüye dönülür.

| Komut | Açıklama |
|---|---|
| `help` | Yetkinizin olduğu komutlar |
| `menu` | BIOS tarzı menüye dön |
| `syslog` | Son sistem log satırları |
| `sysinfo`, `tasks` | Sistem özeti (CPU, sıcaklık, heap, reset nedeni), task tablosu |
| `date [YYYY-MM-DD HH:MM]` | Saati göster / ayarla (ağ olmadığı için SNTP yok) |
| `heartbeat stop\|start` | LD1 yeşil LED'i serbest bırak / geri al |
| `pins` | Pin haritası: `.` serbest, `S` script'te, `Y` sistemde, `K` kilitli |
| `script list` | Kayıtlı script'ler |
| `script show <ad>` | Kodu satır numaralarıyla göster |
| `script new <ad>` | Yeni script: kodu yazın veya yapıştırın, tek başına `.` satırıyla bitirin |
| `script edit <ad>` | Kodu baştan girin |
| `script upload [ad]` | .lua dosyasını YMODEM ile yükleyin (ad verilmezse dosya adı kullanılır) |
| `script desc <ad> <metin>` | Açıklama yaz |
| `script autorun <ad> on\|off` | Açılışta otomatik çalıştır |
| `script del <ad>` | Sil (onay ister) |
| `script run <ad>` | Çalıştır ve çıktıyı canlı izle: **Ctrl+C** durdurur, **q** izlemeyi bırakır |
| `script follow` | Arka planda çalışan script'in çıktısına yeniden bağlan |
| `script stop`, `script status` | Durdur / durum |
| `script log [n]` | Son n satır çıktı |
| `user list\|add\|del\|role\|passwd` | Kullanıcı yönetimi |
| `roles`, `roles set <rol> <yetki,..>` | Rol yetkileri (ör. `roles set viewer dash,script_view`) |
| `passwd`, `whoami`, `logout` | Oturum |
| `reboot`, `factory` | Yeniden başlat / fabrika ayarları (onay ister) |

## Örnek oturum (komut satırı)

```
admin@h723> script new blink
Kodu yazın veya yapıştırın. Bitirmek için yeni satıra tek başına '.' yazıp Enter, iptal için Ctrl+C.
local led = "PB14"
assert(pin_claim(led))
pin_mode(led, OUTPUT)
for i = 1, 10 do
  pin_toggle(led)
  print("adım " .. i)
  delay_ms(300)
end
.
8 satır, 142 bayt alındı
Kaydedildi (#3). Çalıştırmak için: script run blink
admin@h723> script run blink
-- canlı çıktı: Ctrl+C = durdur, q = izlemeyi bırak --
[script] 'blink' başladı
adım 1
adım 2
...
[script] bitti (dönüş 0)
[script] pinler serbest bırakıldı (PB14)
-- script bitti --
```

Uzun kodlar için `script upload` önerilir. Yapıştırma tamponu 2 KB'dır; çok uzun
yapıştırmalarda Tera Term'de "satır başına gecikme" 5-10 ms yapılabilir.

## Bu demoda olmayanlar

- Web arayüzü, REST API, ağ ayarları ve SNTP.
- Bootloader (bu hex bootloader'sızdır; `update` komutu çalışmaz).
- Autorun ile açılan script'in çıktısı ekrana kendiliğinden gelmez. Görmek için `script follow` ya da `script log` kullanın.

Kartta henüz test edilmedi.
