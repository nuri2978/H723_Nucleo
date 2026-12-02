-- SPI kendi kendine test: MISO (PA6) ile MOSI (PB5) pinlerini kabloyla birleştir.
-- Gönderilen baytlar aynen geri okunmalı.
local spi, hz = spi_open("PA5", "PA6", "PB5", 1000000, 0)
print("SPI hızı: " .. hz .. " Hz")

local gonder = {0x12, 0x34, 0xAB, 0xCD}
local al = spi:transfer(gonder)

local ok = true
for i = 1, #gonder do
    print(("gonder 0x%02X  al 0x%02X"):format(gonder[i], al[i]))
    if gonder[i] ~= al[i] then ok = false end
end
print(ok and "LOOPBACK OK" or "LOOPBACK HATALI (kablo?)")
return ok and 0 or -1
