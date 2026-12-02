# ---------------------------------------------------------------------------
# Örnek uygulama: imzalanır (boyut + CRC32) ve bootloader ile birleştirilir.
#   app_blinky_signed.bin : bootloader menüsünden YMODEM ile gönderilir
#   full.hex              : bootloader + imzalı uygulama (ilk ST-Link yüklemesi)
# ---------------------------------------------------------------------------
set(APP_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(APP_LD  ${APP_DIR}/app.ld)

add_executable(app_blinky
    ${PORT_STARTUP}
    ${TP}/cmsis_device_h7/Source/Templates/system_stm32h7xx.c
    ${APP_DIR}/main.c)
set_target_properties(app_blinky PROPERTIES SUFFIX ".elf" LINK_DEPENDS ${APP_LD})
target_include_directories(app_blinky PRIVATE ${CMAKE_SOURCE_DIR}/core)
target_link_libraries(app_blinky PRIVATE mcu_common)
target_compile_options(app_blinky PRIVATE $<$<COMPILE_LANGUAGE:C>:${WARN_FLAGS}>)
target_link_options(app_blinky PRIVATE -T${APP_LD}
    -Wl,-Map=${CMAKE_BINARY_DIR}/app_blinky.map)

add_custom_command(TARGET app_blinky POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:app_blinky> ${CMAKE_BINARY_DIR}/app_blinky.bin
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/app_image.py sign
            ${CMAKE_BINARY_DIR}/app_blinky.bin ${CMAKE_BINARY_DIR}/app_blinky_signed.bin
            ${CMAKE_BINARY_DIR}/app_blinky_signed.hex 0x08040000
    COMMENT "Örnek uygulama imzalanıyor (boyut + CRC32)")

add_custom_target(full_image ALL
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/app_image.py merge
            ${CMAKE_BINARY_DIR}/full.hex
            ${CMAKE_BINARY_DIR}/bootloader.hex ${CMAKE_BINARY_DIR}/app_blinky_signed.hex
    DEPENDS bootloader app_blinky
    COMMENT "full.hex = bootloader + imzalı örnek uygulama")
