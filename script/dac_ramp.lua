-- PA4 (DAC1_OUT1) çıkışında 0 -> 3.3 V testere dişi dalga üretir.
-- Çıkışı PA3'e bağlarsan ADC ile de okuyabilirsin.
local out = "PA4"

while true do
    for v = 0, 4095, 64 do
        dac_write(out, v)
        delay_ms(5)
    end
end
