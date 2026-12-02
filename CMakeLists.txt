# ===========================================================================
# STM32 bootloader: FreeRTOS + Lua script motoru + UART menü + YMODEM güncelleme
#
# Hedef port seçimi:  cmake -DPORT=stm32h7 ...   (port/<PORT>/)
# Çıktılar:
#   bootloader.hex / .bin      : flash başına (0x08000000) yüklenir
#   app_<örnek>_signed.bin     : YMODEM ile gönderilecek imzalı örnek uygulama
#   full.hex                   : bootloader + imzalı örnek uygulama (ilk ST-Link yüklemesi)
# ===========================================================================
cmake_minimum_required(VERSION 3.22)

if(NOT DEFINED PORT)
    set(PORT stm32h7)
endif()
set(PORT ${PORT} CACHE STRING "Hedef port (port/ altındaki dizin adı)")

if(NOT CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE ${CMAKE_SOURCE_DIR}/cmake/arm-none-eabi.cmake)
endif()

project(stm32_boot VERSION 0.2.0 LANGUAGES C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(TP ${CMAKE_SOURCE_DIR}/third_party)
include(${CMAKE_SOURCE_DIR}/port/${PORT}/port.cmake)
include(cmake/third_party.cmake)

string(TIMESTAMP FW_BUILD_DATE "%Y-%m-%d")
set(WARN_FLAGS -Wall -Wextra -Wno-unused-parameter -Wshadow -Wstrict-prototypes)

# ---------------------------------------------------------------------------
# Bootloader
# ---------------------------------------------------------------------------
file(GLOB_RECURSE CORE_SRCS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/core/*.c)

add_executable(bootloader ${PORT_STARTUP} ${CORE_SRCS} ${PORT_SRCS})
set_target_properties(bootloader PROPERTIES SUFFIX ".elf")
target_include_directories(bootloader PRIVATE ${CMAKE_SOURCE_DIR}/core)
target_compile_definitions(bootloader PRIVATE
    FW_VERSION="v${PROJECT_VERSION}"
    FW_BUILD_DATE="${FW_BUILD_DATE}")
target_compile_options(bootloader PRIVATE $<$<COMPILE_LANGUAGE:C>:${WARN_FLAGS}>)
target_link_libraries(bootloader PRIVATE stm32_hal freertos flashdb jsmn lua)
target_link_options(bootloader PRIVATE
    -u _printf_float                     # Lua: print(3.14), string.format("%.1f")
    -T${PORT_LINKER}
    -Wl,-Map=${CMAKE_BINARY_DIR}/bootloader.map,--cref)
set_target_properties(bootloader PROPERTIES LINK_DEPENDS ${PORT_LINKER})

add_custom_command(TARGET bootloader POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:bootloader> ${CMAKE_BINARY_DIR}/bootloader.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:bootloader> ${CMAKE_BINARY_DIR}/bootloader.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:bootloader>
    COMMENT "bootloader hex/bin")

# ---------------------------------------------------------------------------
# Örnek uygulama (porta özgü): imzalanır ve bootloader ile birleştirilir
# ---------------------------------------------------------------------------
if(EXISTS ${PORT_EXAMPLE_DIR}/CMakeLists.txt)
    add_subdirectory(${PORT_EXAMPLE_DIR} examples)
endif()
