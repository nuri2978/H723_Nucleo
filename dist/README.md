# Hazır derlenmiş dosyalar (Ethernet teşhis sürümü)

| Dosya | Ne için |
|---|---|
| `h723_full.hex` | İlk yükleme: bootloader + uygulama. `STM32_Programmer_CLI -c port=SWD -e all -w h723_full.hex -v -rst` |
| `h723_fw_app.bin` | YMODEM güncellemesi (terminalde `update` -> menüde `y`) |
| `h723_fw.hex` | Bootloader'sız uygulama (0x08000000) |
| `h723_bl.hex` | Yalnızca bootloader |
| `led_toggle.wasm` | Örnek script: LD2 (sarı) 500 ms'de bir yanıp söner (kaynak: `script/led_toggle.c`) |
| `button_toggle.wasm` | Örnek script: B1'e her basışta LD3 (kırmızı) yanar/söner (kaynak: `script/button_toggle.c`) |

Kartta henüz test edilmedi.
