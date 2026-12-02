-- LD3 (kırmızı LED, PB14) parlaklığı PWM ile yavaşça artıp azalır.
local led = "PB14"

local timer = pwm_start(led, 1000, 0)          -- 1 kHz, %0
print("PWM basladi, timer: TIM" .. timer)

while true do
    for d = 0, 100, 2 do pwm_duty(led, d) delay_ms(20) end
    for d = 100, 0, -2 do pwm_duty(led, d) delay_ms(20) end
end
