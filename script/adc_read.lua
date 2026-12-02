-- PA3'teki gerilimi (ör. potansiyometre) her 500 ms'de bir yazar.
-- Giriş 0..3.3 V olmalı.
local pin = "PA3"

while true do
    local ham = adc_read(pin)
    print(("%s: %4d  (%d mV)"):format(pin, ham, adc_mv(pin)))
    delay_ms(500)
end
