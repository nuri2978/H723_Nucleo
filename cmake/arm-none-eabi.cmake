# ---------------------------------------------------------------------------
# arm-none-eabi-gcc çapraz derleme toolchain dosyası.
# İşlemci bayrakları seçilen porttan gelir: port/<PORT>/cpu.cmake (MCU_FLAGS).
# Kullanım: cmake -DPORT=stm32h7 -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake ...
# (CMakePresets.json bunu otomatik yapar.)
# ---------------------------------------------------------------------------
set(CMAKE_SYSTEM_NAME      Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

if(NOT DEFINED PORT)
    set(PORT stm32h7)
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES PORT)
include(${CMAKE_CURRENT_LIST_DIR}/../port/${PORT}/cpu.cmake)

set(TOOLCHAIN_PREFIX arm-none-eabi-)
set(CMAKE_C_COMPILER   ${TOOLCHAIN_PREFIX}gcc)
set(CMAKE_ASM_COMPILER ${TOOLCHAIN_PREFIX}gcc)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN_PREFIX}g++)
set(CMAKE_OBJCOPY      ${TOOLCHAIN_PREFIX}objcopy)
set(CMAKE_SIZE         ${TOOLCHAIN_PREFIX}size)

# Derleyici testleri link aşamasında başarısız olmasın diye statik kütüphane dene.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_C_FLAGS_INIT   "${MCU_FLAGS} -ffunction-sections -fdata-sections -fno-common")
set(CMAKE_ASM_FLAGS_INIT "${MCU_FLAGS} -x assembler-with-cpp")
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "${MCU_FLAGS} -specs=nano.specs -specs=nosys.specs -Wl,--gc-sections -Wl,--print-memory-usage")

set(CMAKE_C_FLAGS_DEBUG          "-Og -g3")
set(CMAKE_C_FLAGS_RELEASE        "-Os -g -flto")
set(CMAKE_C_FLAGS_MINSIZEREL     "-Os -g")
set(CMAKE_C_FLAGS_RELWITHDEBINFO "-O2 -g3")

set(CMAKE_EXE_LINKER_FLAGS_RELEASE "-Os -flto")
# LTO kütüphane arşivleri için gcc-ar/gcc-ranlib gerekir
set(CMAKE_AR     ${TOOLCHAIN_PREFIX}gcc-ar)
set(CMAKE_RANLIB ${TOOLCHAIN_PREFIX}gcc-ranlib)
set(CMAKE_C_ARCHIVE_CREATE "<CMAKE_AR> qcs <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_C_ARCHIVE_FINISH "<CMAKE_RANLIB> <TARGET>")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
