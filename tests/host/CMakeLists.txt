# ---------------------------------------------------------------------------
# PC üzerinde çalışan birim testleri (donanımdan bağımsız saf C modülleri).
#   cmake -S tests/host -B build/host && cmake --build build/host && ctest --test-dir build/host
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.22)
project(h723_host_tests C)

set(CMAKE_C_STANDARD 11)
set(FW ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware)

add_compile_options(-Wall -Wextra -Werror -fsanitize=address,undefined -g)
add_link_options(-fsanitize=address,undefined)

enable_testing()

add_executable(test_util test_util.c ${FW}/util/json_writer.c ${FW}/util/fmt.c ${FW}/util/json_reader.c ${FW}/util/timeconv.c ${FW}/util/net_validate.c)
target_include_directories(test_util PRIVATE ${FW} ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/jsmn)
add_test(NAME util COMMAND test_util)

add_executable(test_crypto test_crypto.c ${FW}/util/sha256.c)
target_include_directories(test_crypto PRIVATE ${FW} ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME crypto COMMAND test_crypto)

# --- WAMR entegrasyon testi: script_natives.c + gerçek .wasm modülleri -------
find_program(CLANG_WASM clang)
if(CLANG_WASM)
    add_subdirectory(wamr_vm)
    set(SCRIPT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../script)
    set(WASM_OUT ${CMAKE_CURRENT_BINARY_DIR}/wasm)
    set(WASM_FLAGS --target=wasm32 -O2 -nostdlib -I${SCRIPT_DIR} -mcpu=mvp -mmutable-globals
        -msign-ext -mbulk-memory -Wl,--no-entry -Wl,--export=run -Wl,--allow-undefined
        -Wl,-z,stack-size=8192 -Wl,--strip-all)
    set(WASM_FILES)
    foreach(src ${SCRIPT_DIR}/blink.c ${SCRIPT_DIR}/led_toggle.c ${SCRIPT_DIR}/button_toggle.c
                ${CMAKE_CURRENT_SOURCE_DIR}/wasm/unclaimed.c
                ${CMAKE_CURRENT_SOURCE_DIR}/wasm/retval.c)
        get_filename_component(n ${src} NAME_WE)
        add_custom_command(OUTPUT ${WASM_OUT}/${n}.wasm
            COMMAND ${CMAKE_COMMAND} -E make_directory ${WASM_OUT}
            COMMAND ${CLANG_WASM} ${WASM_FLAGS} -Wl,--initial-memory=65536 -Wl,--max-memory=65536
                    -o ${WASM_OUT}/${n}.wasm ${src}
            DEPENDS ${src})
        list(APPEND WASM_FILES ${WASM_OUT}/${n}.wasm)
    endforeach()
    add_custom_command(OUTPUT ${WASM_OUT}/bigmem.wasm
        COMMAND ${CLANG_WASM} ${WASM_FLAGS}
                -o ${WASM_OUT}/bigmem.wasm ${CMAKE_CURRENT_SOURCE_DIR}/wasm/bigmem.c
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/wasm/bigmem.c)
    list(APPEND WASM_FILES ${WASM_OUT}/bigmem.wasm)
    add_custom_target(test_wasm_modules DEPENDS ${WASM_FILES})

    add_executable(test_script test_script.c ${FW}/script/script_natives.c)
    add_dependencies(test_script test_wasm_modules)
    target_include_directories(test_script PRIVATE ${FW} ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(test_script PRIVATE WASM_DIR="${WASM_OUT}")
    target_compile_options(test_script PRIVATE -Wno-unused-parameter)
    target_link_libraries(test_script PRIVATE vmlib_host)
    add_test(NAME script COMMAND test_script)
endif()

# --- Bootloader: YMODEM alıcısı ve CRC ------------------------------------------
add_executable(test_ymodem test_ymodem.c ../../bootloader/ymodem.c ../../common/crc32.c)
target_include_directories(test_ymodem PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../bootloader ${CMAKE_CURRENT_SOURCE_DIR}/../../common)
add_test(NAME ymodem COMMAND test_ymodem)
