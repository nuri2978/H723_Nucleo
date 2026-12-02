# Hazır derlenmiş dosyalar (STM32H7 / NUCLEO-H723ZG)

| Dosya | Ne için |
|---|---|
| `full.hex` | **İlk yükleme:** bootloader + imzalı örnek uygulama. `STM32_Programmer_CLI -c port=SWD -w full.hex -v -rst` |
| `bootloader.hex` | Yalnızca bootloader (0x08000000, 256 KB) |
| `app_blinky_signed.bin` | Örnek uygulama: menüde **Uygulama > YMODEM ile güncelle** ile gönderilir |

- `-e all` **kullanmayın**; kullanıcılar ve script'ler (flash sektör 5-7) silinir.
- Terminal: ST-Link COM portu, 115200 8N1, akış kontrolü yok, UTF-8, 80x24.
- Açılışta 30 sn içinde bir tuşa basın; giriş: `admin` / `admin123` (değiştirmediyseniz).
- Örnek uygulamada `b` tuşu bootloader menüsüne döner.
- PuTTY/MobaXterm ile YMODEM göndermek için: `python tools/ymodem_send.py COM5 app_blinky_signed.bin`
  (önce terminal oturumunu kapatın).

Örnek Lua script'leri: `script/` klasöründe. Menüde **Script > Yeni script yaz**
ile editöre yapıştırın ya da **YMODEM ile .lua yükle** ile gönderin.

Kartta henüz test edilmedi.
