-- LD3 (kırmızı) yanıp söner; B1 basılıyken hızlanır. Her 10 yanışta süreyi yazar.

pin_claim("PB14"); pin_mode("PB14", OUTPUT)
pin_claim("PC13"); pin_mode("PC13", INPUT)
print("blink basladi")

local n = 0
while true do
    pin_toggle("PB14")
    n = n + 1
    if n % 20 == 0 then
        print(("%d yanis, %.1f sn"):format(n // 2, millis() / 1000))
    end
    delay_ms(pin_read("PC13") == 1 and 100 or 500)
end
