# ---------------------------------------------------------------------------
# Üçüncü parti kütüphaneler: STM32 HAL, FreeRTOS, lwIP, LAN8742
# Her biri ayrı bir statik kütüphane olarak derlenir; ortak ayar başlıkları
# (stm32h7xx_hal_conf.h, FreeRTOSConfig.h, lwipopts.h) firmware/config altında.
# ---------------------------------------------------------------------------
set(TP ${CMAKE_SOURCE_DIR}/third_party)
set(CFG_DIR ${CMAKE_SOURCE_DIR}/firmware/config)

# --- Ortak arayüz: MCU tanımları ve config dizini ---------------------------
add_library(mcu_common INTERFACE)
target_compile_definitions(mcu_common INTERFACE STM32H723xx USE_HAL_DRIVER USE_PWR_LDO_SUPPLY)
target_include_directories(mcu_common INTERFACE
    ${CFG_DIR}
    ${TP}/cmsis_core/Include
    ${TP}/cmsis_device_h7/Include
    ${TP}/stm32h7xx_hal_driver/Inc)

# --- STM32H7 HAL --------------------------------------------------------------
set(HAL_MODULES
    cortex rcc rcc_ex gpio pwr pwr_ex flash flash_ex dma dma_ex mdma
    tim tim_ex uart uart_ex eth eth_ex adc adc_ex rng rng_ex rtc rtc_ex exti)
set(HAL_SRCS ${TP}/stm32h7xx_hal_driver/Src/stm32h7xx_hal.c)
foreach(m ${HAL_MODULES})
    list(APPEND HAL_SRCS ${TP}/stm32h7xx_hal_driver/Src/stm32h7xx_hal_${m}.c)
endforeach()
add_library(stm32_hal STATIC ${HAL_SRCS})
target_link_libraries(stm32_hal PUBLIC mcu_common)
target_compile_options(stm32_hal PRIVATE -w)

# --- FreeRTOS -------------------------------------------------------------------
set(FREERTOS_DIR ${TP}/FreeRTOS-Kernel)
add_library(freertos STATIC
    ${FREERTOS_DIR}/tasks.c
    ${FREERTOS_DIR}/queue.c
    ${FREERTOS_DIR}/list.c
    ${FREERTOS_DIR}/timers.c
    ${FREERTOS_DIR}/event_groups.c
    ${FREERTOS_DIR}/stream_buffer.c
    ${FREERTOS_DIR}/portable/MemMang/heap_4.c
    ${FREERTOS_DIR}/portable/GCC/ARM_CM4F/port.c)
target_include_directories(freertos PUBLIC
    ${FREERTOS_DIR}/include
    ${FREERTOS_DIR}/portable/GCC/ARM_CM4F)
target_link_libraries(freertos PUBLIC mcu_common)

# --- lwIP -----------------------------------------------------------------------
set(LWIP_DIR ${TP}/lwip)
include(${LWIP_DIR}/src/Filelists.cmake)
add_library(lwip STATIC
    ${lwipcore_SRCS} ${lwipcore4_SRCS} ${lwipapi_SRCS}
    ${LWIP_DIR}/src/netif/ethernet.c
    ${lwipsntp_SRCS}
    ${LWIP_DIR}/contrib/ports/freertos/sys_arch.c)
target_include_directories(lwip PUBLIC
    ${LWIP_DIR}/src/include
    ${LWIP_DIR}/contrib/ports/freertos/include
    ${CFG_DIR}/lwip)
target_link_libraries(lwip PUBLIC freertos)
target_compile_options(lwip PRIVATE -w)

# --- LAN8742 PHY sürücüsü (ST BSP bileşeni) ------------------------------------
add_library(lan8742 STATIC ${TP}/lan8742/lan8742.c)
target_include_directories(lan8742 PUBLIC ${TP}/lan8742)
target_link_libraries(lan8742 PUBLIC mcu_common)
