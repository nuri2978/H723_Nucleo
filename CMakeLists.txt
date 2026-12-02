# ===========================================================================
# NUCLEO-H723ZG firmware: FreeRTOS + lwIP web sunucusu + WASM script motoru
# ===========================================================================
cmake_minimum_required(VERSION 3.22)

if(NOT CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE ${CMAKE_SOURCE_DIR}/cmake/arm-none-eabi.cmake)
endif()

project(h723_fw VERSION 0.1.0 LANGUAGES C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# ---------------------------------------------------------------------------
# Flash yerleşimi (1 MB, 8 x 128 KB sektör)
#   Sektör 0     : bootloader (H723_WITH_BOOTLOADER=ON ise)
#   Sektör 0/1-4 : uygulama
#   Sektör 5-7   : kalıcı depolama (FlashDB KVDB, 384 KB)
# ---------------------------------------------------------------------------
option(H723_WITH_BOOTLOADER "Uygulamayı bootloader arkasına (0x08020000) yerleştir" OFF)
option(H723_UART_ONLY "Demo: Ethernet/web yok, tüm yönetim UART terminalinden" OFF)

set(FLASH_BASE_ADDR    0x08000000)
set(FLASH_STORAGE_ADDR 0x080A0000)
set(FLASH_STORAGE_SIZE 0x00060000)
if(H723_WITH_BOOTLOADER)
    set(APP_FLASH_ORIGIN 0x08020000)
    set(APP_FLASH_SIZE   0x00080000)
else()
    set(APP_FLASH_ORIGIN 0x08000000)
    set(APP_FLASH_SIZE   0x000A0000)
endif()

configure_file(${CMAKE_SOURCE_DIR}/linker/h723_app.ld.in ${CMAKE_BINARY_DIR}/h723_app.ld @ONLY)

include(cmake/third_party.cmake)

# ---------------------------------------------------------------------------
# Web arayüzü: index.html -> gzip -> web_index.h (MOCK=false)
# ---------------------------------------------------------------------------
set(WEB_GEN_DIR ${CMAKE_BINARY_DIR}/generated)
add_custom_command(
    OUTPUT  ${WEB_GEN_DIR}/web_index.h
    COMMAND ${CMAKE_COMMAND} -E make_directory ${WEB_GEN_DIR}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/html2c.py
            ${CMAKE_SOURCE_DIR}/web/index.html ${WEB_GEN_DIR}/web_index.h
    DEPENDS ${CMAKE_SOURCE_DIR}/web/index.html ${CMAKE_SOURCE_DIR}/tools/html2c.py
    COMMENT "index.html -> web_index.h (gzip)")
add_custom_target(web_assets DEPENDS ${WEB_GEN_DIR}/web_index.h)

# ---------------------------------------------------------------------------
# Firmware
# ---------------------------------------------------------------------------
file(GLOB_RECURSE FW_SRCS CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/firmware/*.c)

# UART demo: ağ yığını, web sunucusu ve REST API derlenmez; script yükleme için
# bootloader'daki donanımdan bağımsız YMODEM alıcısı uygulamaya eklenir.
if(H723_UART_ONLY)
    list(FILTER FW_SRCS EXCLUDE REGEX "/firmware/(api|net)/")
    list(FILTER FW_SRCS EXCLUDE REGEX "/firmware/(drivers/ethernetif|auth/session)\\.c$")
    list(APPEND FW_SRCS ${CMAKE_SOURCE_DIR}/bootloader/ymodem.c ${CMAKE_SOURCE_DIR}/common/crc32.c)
endif()

string(TIMESTAMP FW_BUILD_DATE "%Y-%m-%d")

add_executable(h723_fw
    ${CMAKE_SOURCE_DIR}/third_party/cmsis_device_h7/Source/Templates/gcc/startup_stm32h723xx.s
    ${CMAKE_SOURCE_DIR}/third_party/cmsis_device_h7/Source/Templates/system_stm32h7xx.c
    ${FW_SRCS})
set_target_properties(h723_fw PROPERTIES SUFFIX ".elf")
if(NOT H723_UART_ONLY)
    add_dependencies(h723_fw web_assets)
endif()

target_include_directories(h723_fw PRIVATE
    ${CMAKE_SOURCE_DIR}/firmware
    ${CMAKE_SOURCE_DIR}/common
    ${CMAKE_SOURCE_DIR}/bootloader
    ${WEB_GEN_DIR})

target_compile_definitions(h723_fw PRIVATE
    FW_VERSION="v${PROJECT_VERSION}"
    FW_BUILD_DATE="${FW_BUILD_DATE}"
    APP_FLASH_ORIGIN=${APP_FLASH_ORIGIN}
    FLASH_STORAGE_ADDR=${FLASH_STORAGE_ADDR}
    FLASH_STORAGE_SIZE=${FLASH_STORAGE_SIZE}
    H723_WITH_BOOTLOADER=$<BOOL:${H723_WITH_BOOTLOADER}>
    H723_UART_ONLY=$<BOOL:${H723_UART_ONLY}>)

target_compile_options(h723_fw PRIVATE
    $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra -Wno-unused-parameter -Wshadow -Wstrict-prototypes>)

if(H723_UART_ONLY)
    target_link_libraries(h723_fw PRIVATE stm32_hal freertos flashdb jsmn lua)
else()
    target_link_libraries(h723_fw PRIVATE stm32_hal freertos lwip lan8742 flashdb jsmn lua)
endif()

target_link_options(h723_fw PRIVATE
    -u _printf_float                     # Lua: print(3.14), string.format("%.1f")
    -T${CMAKE_BINARY_DIR}/h723_app.ld
    -Wl,-Map=${CMAKE_BINARY_DIR}/h723_fw.map,--cref)
set_target_properties(h723_fw PROPERTIES LINK_DEPENDS ${CMAKE_BINARY_DIR}/h723_app.ld)

add_custom_command(TARGET h723_fw POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:h723_fw> ${CMAKE_BINARY_DIR}/h723_fw.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:h723_fw> ${CMAKE_BINARY_DIR}/h723_fw.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:h723_fw>
    COMMENT "hex/bin üretiliyor")

# ---------------------------------------------------------------------------
# Bootloader imzalı imaj: h723_fw_app.bin (YMODEM ile gönderilir),
# h723_fw_app.hex ve h723_full.hex (bootloader + uygulama, ilk ST-Link yüklemesi)
# ---------------------------------------------------------------------------
if(H723_WITH_BOOTLOADER)
    add_custom_command(TARGET h723_fw POST_BUILD
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/app_image.py sign
                ${CMAKE_BINARY_DIR}/h723_fw.bin ${CMAKE_BINARY_DIR}/h723_fw_app.bin
                ${CMAKE_BINARY_DIR}/h723_fw_app.hex ${APP_FLASH_ORIGIN}
        COMMENT "Uygulama imajı imzalanıyor (boyut + CRC32)")
    add_custom_target(full_image ALL
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/app_image.py merge
                ${CMAKE_BINARY_DIR}/h723_full.hex
                ${CMAKE_BINARY_DIR}/h723_bl.hex ${CMAKE_BINARY_DIR}/h723_fw_app.hex
        DEPENDS h723_fw h723_bl
        COMMENT "h723_full.hex = bootloader + imzalı uygulama")
endif()

# ---------------------------------------------------------------------------
# Bootloader (sektör 0): RTOS yok, HSI 64 MHz, USART3 YMODEM
# ---------------------------------------------------------------------------
add_executable(h723_bl
    ${CMAKE_SOURCE_DIR}/third_party/cmsis_device_h7/Source/Templates/gcc/startup_stm32h723xx.s
    ${CMAKE_SOURCE_DIR}/third_party/cmsis_device_h7/Source/Templates/system_stm32h7xx.c
    ${CMAKE_SOURCE_DIR}/bootloader/bl_main.c
    ${CMAKE_SOURCE_DIR}/bootloader/bl_hw.c
    ${CMAKE_SOURCE_DIR}/bootloader/ymodem.c
    ${CMAKE_SOURCE_DIR}/bootloader/bl_syscalls.c
    ${CMAKE_SOURCE_DIR}/common/crc32.c)
set_target_properties(h723_bl PROPERTIES SUFFIX ".elf")
target_include_directories(h723_bl PRIVATE ${CMAKE_SOURCE_DIR}/bootloader ${CMAKE_SOURCE_DIR}/common)
target_compile_options(h723_bl PRIVATE -Os
    $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra -Wno-unused-parameter -Wshadow -Wstrict-prototypes>)
target_link_libraries(h723_bl PRIVATE stm32_hal)
target_link_options(h723_bl PRIVATE
    -T${CMAKE_SOURCE_DIR}/bootloader/h723_bl.ld
    -Wl,-Map=${CMAKE_BINARY_DIR}/h723_bl.map)
set_target_properties(h723_bl PROPERTIES LINK_DEPENDS ${CMAKE_SOURCE_DIR}/bootloader/h723_bl.ld)
add_custom_command(TARGET h723_bl POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:h723_bl> ${CMAKE_BINARY_DIR}/h723_bl.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:h723_bl> ${CMAKE_BINARY_DIR}/h723_bl.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:h723_bl>
    COMMENT "Bootloader hex/bin")
