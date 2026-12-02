-- I2C veri yolunu tarar ve bulunan cihazların adreslerini yazar.
-- SCL = PB8, SDA = PB9 (istediğin pinleri yazabilirsin; firmware uygun I2C'yi bulur).
local i2c = i2c_open("PB8", "PB9", 100)

local bulunan = i2c:scan()
if #bulunan == 0 then
    print("cihaz bulunamadi (pull-up dirençlerini kontrol et)")
end
for _, adr in ipairs(bulunan) do
    print(("cihaz: 0x%02X"):format(adr))
end
return #bulunan
