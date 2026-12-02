# ---------------------------------------------------------------------------
# Porttan bağımsız üçüncü parti kütüphaneler: FreeRTOS, FlashDB, jsmn, Lua.
# HAL ve mcu_common port/<PORT>/port.cmake'te tanımlanır. Ortak ayar başlıkları
# (FreeRTOSConfig.h, fdb_cfg.h, fal_cfg.h) core/config altında.
# ---------------------------------------------------------------------------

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
    ${FREERTOS_DIR}/portable/GCC/${PORT_FREERTOS_ARCH}/port.c)
target_include_directories(freertos PUBLIC
    ${FREERTOS_DIR}/include
    ${FREERTOS_DIR}/portable/GCC/${PORT_FREERTOS_ARCH})
target_link_libraries(freertos PUBLIC mcu_common)

# --- FlashDB (KVDB, FAL modu) -------------------------------------------------
set(FDB_DIR ${TP}/FlashDB)
add_library(flashdb STATIC
    ${FDB_DIR}/src/fdb.c
    ${FDB_DIR}/src/fdb_kvdb.c
    ${FDB_DIR}/src/fdb_utils.c
    ${FDB_DIR}/port/fal/src/fal.c
    ${FDB_DIR}/port/fal/src/fal_flash.c
    ${FDB_DIR}/port/fal/src/fal_partition.c)
target_include_directories(flashdb PUBLIC ${FDB_DIR}/inc ${FDB_DIR}/port/fal/inc)
target_link_libraries(flashdb PUBLIC freertos)
target_compile_options(flashdb PRIVATE -w)

# --- jsmn (başlık dosyası JSON ayrıştırıcı) -------------------------------------
add_library(jsmn INTERFACE)
target_include_directories(jsmn INTERFACE ${TP}/jsmn)

# --- Lua 5.4 (yalnızca çekirdek + güvenli kütüphaneler; io/os/debug/package yok) ---
set(LUA_DIR ${TP}/lua)
set(LUA_CORE lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes
             lparser lstate lstring ltable ltm lundump lvm lzio
             lauxlib lbaselib lcorolib lmathlib lstrlib ltablib lutf8lib)
set(LUA_SRCS)
foreach(f ${LUA_CORE})
    list(APPEND LUA_SRCS ${LUA_DIR}/${f}.c)
endforeach()
add_library(lua STATIC ${LUA_SRCS})
target_include_directories(lua PUBLIC ${LUA_DIR})
target_link_libraries(lua PUBLIC m)
target_compile_options(lua PRIVATE -w -include ${CMAKE_SOURCE_DIR}/core/script/lua_port.h)
