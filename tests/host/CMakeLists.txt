# ---------------------------------------------------------------------------
# PC üzerinde çalışan birim testleri (donanımdan bağımsız saf C modülleri).
#   cmake -S tests/host -B build/host && cmake --build build/host && ctest --test-dir build/host
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.22)
project(boot_host_tests C)

set(CMAKE_C_STANDARD 11)
set(FW ${CMAKE_CURRENT_SOURCE_DIR}/../../core)
set(PORT_H7 ${CMAKE_CURRENT_SOURCE_DIR}/../../port/stm32h7)   # pin tablosu için

add_compile_options(-Wall -Wextra -Werror -fsanitize=address,undefined -g)
add_link_options(-fsanitize=address,undefined)

enable_testing()

add_executable(test_util test_util.c ${FW}/util/json_writer.c ${FW}/util/fmt.c ${FW}/util/json_reader.c ${FW}/util/timeconv.c)
target_include_directories(test_util PRIVATE ${FW} ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/jsmn)
add_test(NAME util COMMAND test_util)

add_executable(test_crypto test_crypto.c ${FW}/util/sha256.c)
target_include_directories(test_crypto PRIVATE ${FW} ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME crypto COMMAND test_crypto)

# --- Lua script ortamı: gerçek Lua çekirdeği + lua_api.c + örnek script'ler -----
set(LUA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/lua)
set(LUA_CORE lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes
             lparser lstate lstring ltable ltm lundump lvm lzio
             lauxlib lbaselib lcorolib lmathlib lstrlib ltablib lutf8lib)
set(LUA_SRCS)
foreach(f ${LUA_CORE})
    list(APPEND LUA_SRCS ${LUA_DIR}/${f}.c)
endforeach()
add_library(lua_host STATIC ${LUA_SRCS})
target_include_directories(lua_host PUBLIC ${LUA_DIR})
target_compile_options(lua_host PRIVATE -w -Wno-error -include ${FW}/script/lua_port.h)
target_link_libraries(lua_host PUBLIC m)

add_executable(test_lua test_lua.c ${FW}/script/lua_api.c ${FW}/script/lua_periph.c ${FW}/script/pinmap.c)
target_include_directories(test_lua PRIVATE ${FW} ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../port ${PORT_H7})
target_compile_definitions(test_lua PRIVATE SCRIPT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../script")
target_compile_options(test_lua PRIVATE -Wno-unused-parameter)
target_link_libraries(test_lua PRIVATE lua_host)
add_test(NAME lua COMMAND test_lua)

# --- Bootloader: YMODEM alıcısı ve CRC ------------------------------------------
add_executable(test_ymodem test_ymodem.c ${FW}/boot/ymodem.c ${FW}/boot/crc32.c)
target_include_directories(test_ymodem PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${FW})
add_test(NAME ymodem COMMAND test_ymodem)

# --- tools/ymodem_send.py <-> bootloader alıcısı (stdin/stdout borusu üzerinden) --
find_package(Python3 COMPONENTS Interpreter)
add_executable(ym_rx ym_rx.c ${FW}/boot/ymodem.c ${FW}/boot/crc32.c)
target_include_directories(ym_rx PRIVATE ${FW})
if(Python3_FOUND)
    add_test(NAME ymodem_send COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_ymodem_send.py
             $<TARGET_FILE:ym_rx> ${CMAKE_CURRENT_SOURCE_DIR}/../../tools)
endif()
