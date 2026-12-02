-- LD2 (sarı LED, PE1) 500 ms'de bir yanıp söner.
-- "Durdur" ile durur; script bitince pin eski hâline döner.

local led = "PE1"

assert(pin_claim(led))
pin_mode(led, OUTPUT)
print("LD2 toggle basladi")

while true do
    pin_toggle(led)
    delay_ms(500)
end
