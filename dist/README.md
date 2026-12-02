# Hazır derlenmiş dosyalar (Lua + ADC/DAC/PWM/I2C/SPI/UART)

| Dosya | Ne için |
|---|---|
| `h723_full.hex` | İlk yükleme: bootloader + uygulama. `STM32_Programmer_CLI -c port=SWD -e all -w h723_full.hex -v -rst` |
| `h723_fw_app.bin` | YMODEM güncellemesi (terminalde `update` -> menüde `y`) |
| `h723_fw.hex` | Bootloader'sız uygulama (0x08000000) |
| `h723_bl.hex` | Yalnızca bootloader |

Kartta henüz test edilmedi.

Örnek Lua script'leri: `script/` klasöründe; web arayüzünde editöre yapıştırıp ▶ Çalıştır.
