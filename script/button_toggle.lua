-- B1 mavi butona (PC13) her basışta LD3 (kırmızı LED, PB14) yanar/söner.

local led, btn = "PB14", "PC13"

assert(pin_claim(led))
assert(pin_claim(btn))
pin_mode(led, OUTPUT)
pin_mode(btn, INPUT)
pin_write(led, 0)
print("B1'e basin: LD3 yanar/soner")

local onceki = 0
local durum = 0
while true do
    local simdi = pin_read(btn)
    if simdi == 1 and onceki == 0 then      -- basılma anı
        durum = 1 - durum
        pin_write(led, durum)
        print(durum == 1 and "LD3 ON" or "LD3 OFF")
        delay_ms(30)                         -- buton arkı (debounce)
    end
    onceki = simdi
    delay_ms(10)
end
