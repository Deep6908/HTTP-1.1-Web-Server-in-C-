cmake_minimum_required(VERSION 3.20)
project(http_server CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ── Compiler flags ────────────────────────────────────────────────────────────
set(COMMON_FLAGS -O2 -Wall -Wextra -Wno-unused-parameter)

# ── Optional sanitizer build ──────────────────────────────────────────────────
option(SANITIZE "Enable AddressSanitizer + UBSan" OFF)

# ── Source files (shared between server and test targets) ─────────────────────
set(SERVER_SRCS
    src/utils.cpp
    src/logger.cpp
    src/config.cpp
    src/http_parser.cpp
    src/http_response.cpp
    src/cache.cpp
    src/static_handler.cpp
    src/thread_pool.cpp
    src/connection.cpp
    src/server.cpp
)

# ── Main server binary ────────────────────────────────────────────────────────
add_executable(http_server ${SERVER_SRCS} src/main.cpp)
target_include_directories(http_server PRIVATE src)
target_compile_options(http_server PRIVATE ${COMMON_FLAGS})
target_link_libraries(http_server PRIVATE pthread)

if(SANITIZE)
    target_compile_options(http_server PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(http_server PRIVATE -fsanitize=address,undefined)
endif()

# ── Catch2 via FetchContent ───────────────────────────────────────────────────
include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.5.2
)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)

# ── Test executables ──────────────────────────────────────────────────────────
function(add_unit_test name src)
    add_executable(${name} ${src} ${SERVER_SRCS})
    target_include_directories(${name} PRIVATE src)
    target_compile_options(${name} PRIVATE ${COMMON_FLAGS})
    target_link_libraries(${name} PRIVATE Catch2::Catch2WithMain pthread)
    if(SANITIZE)
        target_compile_options(${name} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${name} PRIVATE -fsanitize=address,undefined)
    endif()
    catch_discover_tests(${name})
endfunction()

enable_testing()
add_unit_test(test_http_parser tests/test_http_parser.cpp)
add_unit_test(test_cache       tests/test_cache.cpp)
add_unit_test(test_config      tests/test_config.cpp)

# ── Convenience targets ───────────────────────────────────────────────────────
add_custom_target(run_tests
    COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
    DEPENDS test_http_parser test_cache test_config
)
