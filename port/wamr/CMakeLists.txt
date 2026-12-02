# ---------------------------------------------------------------------------
# WAMR (wasm-micro-runtime) statik kütüphanesi: "vmlib"
# runtime_lib.cmake dizin kapsamlı tanımlar eklediği için ayrı bir alt
# dizinde derlenir; firmware'e yalnızca public include'lar açılır.
# ---------------------------------------------------------------------------
set(WAMR_ROOT_DIR ${CMAKE_SOURCE_DIR}/third_party/wasm-micro-runtime)

set(WAMR_BUILD_PLATFORM        "h723")
set(SHARED_PLATFORM_CONFIG     ${CMAKE_CURRENT_SOURCE_DIR}/shared_platform.cmake)
# Hard-float ABI ile derlediğimiz için VFP çağrı kuralı gerekli (THUMBV7EM + VFP).
set(WAMR_BUILD_TARGET          "THUMBV7EM_VFP")
set(WAMR_BUILD_INTERP          1)
set(WAMR_BUILD_FAST_INTERP     1)
set(WAMR_BUILD_AOT             1)
set(WAMR_BUILD_JIT             0)
set(WAMR_BUILD_LIBC_BUILTIN    0)
set(WAMR_BUILD_LIBC_WASI       0)
set(WAMR_BUILD_MULTI_MODULE    0)
set(WAMR_BUILD_THREAD_MGR      0)
set(WAMR_BUILD_LIB_PTHREAD     0)
set(WAMR_BUILD_SHARED_MEMORY   0)
set(WAMR_BUILD_SIMD            0)
set(WAMR_BUILD_REF_TYPES       1)   # clang 19+ varsayılan özellikleri
set(WAMR_BUILD_BULK_MEMORY     1)
set(WAMR_BUILD_TAIL_CALL       0)
set(WAMR_BUILD_GC              0)
set(WAMR_BUILD_MINI_LOADER     0)
set(WAMR_BUILD_MEMORY_PROFILING 0)
set(WAMR_BUILD_DUMP_CALL_STACK 0)
set(WAMR_BUILD_CUSTOM_NAME_SECTION 0)
set(WAMR_BUILD_LOAD_CUSTOM_SECTION 0)
set(WAMR_DISABLE_HW_BOUND_CHECK 1)
set(WAMR_DISABLE_STACK_HW_BOUND_CHECK 1)
set(WAMR_DISABLE_WAKEUP_BLOCKING_OP 1)

include(${WAMR_ROOT_DIR}/build-scripts/runtime_lib.cmake)

add_library(vmlib STATIC ${WAMR_RUNTIME_LIB_SOURCE})
target_link_libraries(vmlib PUBLIC freertos m)
target_include_directories(vmlib PUBLIC ${WAMR_ROOT_DIR}/core/iwasm/include)
target_compile_options(vmlib PRIVATE -w)
