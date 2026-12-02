-- UART yankı: gelen her satırı başına "> " ekleyerek geri gönderir ve konsola yazar.
-- TX = PD5, RX = PD6 (USB-seri dönüştürücü bağla: onun RX'i -> PD5, TX'i -> PD6, GND).
local u = uart_open("PD5", "PD6", 115200)
u:write("H723 hazir\r\n")

while true do
    local satir = u:readline(1000)
    if satir then
        print("geldi: " .. satir)
        u:write("> " .. satir .. "\r\n")
    end
end
