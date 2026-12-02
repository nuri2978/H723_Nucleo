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

add_executable(test_util test_util.c ${FW}/util/json_writer.c ${FW}/util/fmt.c ${FW}/util/json_reader.c ${FW}/util/timeconv.c)
target_include_directories(test_util PRIVATE ${FW} ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/jsmn)
add_test(NAME util COMMAND test_util)

add_executable(test_crypto test_crypto.c ${FW}/util/sha256.c)
target_include_directories(test_crypto PRIVATE ${FW} ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME crypto COMMAND test_crypto)
