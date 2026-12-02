# ---------------------------------------------------------------------------
# STM32H7 portu (NUCLEO-H723ZG). Kök CMakeLists.txt bu dosyadan şunları bekler:
#   mcu_common (INTERFACE)  : MCU tanımları + include dizinleri
#   stm32_hal  (STATIC)     : kullanılan HAL modülleri
#   PORT_SRCS, PORT_STARTUP, PORT_LINKER, PORT_FREERTOS_ARCH
# ---------------------------------------------------------------------------
set(PORT_DIR ${CMAKE_CURRENT_LIST_DIR})

add_library(mcu_common INTERFACE)
target_compile_definitions(mcu_common INTERFACE STM32H723xx USE_HAL_DRIVER USE_PWR_LDO_SUPPLY)
target_include_directories(mcu_common INTERFACE
    ${PORT_DIR}
    ${CMAKE_SOURCE_DIR}/port
    ${CMAKE_SOURCE_DIR}/core/config
    ${TP}/cmsis_core/Include
    ${TP}/cmsis_device_h7/Include
    ${TP}/stm32h7xx_hal_driver/Inc)

set(HAL_MODULES
    cortex rcc rcc_ex gpio pwr pwr_ex flash flash_ex dma dma_ex mdma
    tim tim_ex uart uart_ex adc adc_ex rng rng_ex rtc rtc_ex exti
    i2c i2c_ex spi spi_ex)
set(HAL_SRCS ${TP}/stm32h7xx_hal_driver/Src/stm32h7xx_hal.c)
foreach(m ${HAL_MODULES})
    list(APPEND HAL_SRCS ${TP}/stm32h7xx_hal_driver/Src/stm32h7xx_hal_${m}.c)
endforeach()
add_library(stm32_hal STATIC ${HAL_SRCS})
target_link_libraries(stm32_hal PUBLIC mcu_common)
target_compile_options(stm32_hal PRIVATE -w)

file(GLOB PORT_SRCS CONFIGURE_DEPENDS ${PORT_DIR}/*.c ${CMAKE_SOURCE_DIR}/port/stm32/*.c)
list(APPEND PORT_SRCS ${TP}/cmsis_device_h7/Source/Templates/system_stm32h7xx.c)
set(PORT_STARTUP ${TP}/cmsis_device_h7/Source/Templates/gcc/startup_stm32h723xx.s)
set(PORT_LINKER  ${PORT_DIR}/stm32h723.ld)
set(PORT_FREERTOS_ARCH ARM_CM4F)       # H7 (r1p1) için CM4F portu kullanılır

# Örnek uygulama (bootloader'ın arkasına yüklenen ayrı firmware)
set(PORT_EXAMPLE_DIR ${CMAKE_SOURCE_DIR}/examples/${PORT}_blinky)
