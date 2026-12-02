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

ST-Link sanal COM portu: **115200 8N1**, akış kontrolü yok.

- Tera Term: Ayarlar > Terminal > Yeni satır > Alma: `AUTO`, Gönderme: `CR`; Yerel yankı kapalı.
- PuTTY de olur. Ancak YMODEM ile dosya göndermek için Tera Term ya da ExtraPuTTY gerekir.

Renkli çıktı için ANSI desteği gerekir (Tera Term ve PuTTY'de vardır).

## Giriş

```
H723 UART terminali (demo) - giriş: admin
Şifre: ********          (varsayılan admin123)
Hoş geldin admin (admin). Komutlar için 'help'.
admin@h723>
```

## Komutlar

| Komut | Açıklama |
|---|---|
| `help` | Yetkinizin olduğu komutlar |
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

## Örnek oturum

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
