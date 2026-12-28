cmake_minimum_required(VERSION 3.16)
project(Archivero2Adico VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenSSL REQUIRED)

add_library(archivero_core STATIC
    src/abc_cipher.cpp
    src/compressor_2adic.cpp
)
target_include_directories(archivero_core PUBLIC src)
target_link_libraries(archivero_core PUBLIC OpenSSL::Crypto)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(archivero_core PUBLIC -O2 -Wall -Wextra)
endif()

add_executable(archivero src/main.cpp)
target_link_libraries(archivero PRIVATE archivero_core)

add_executable(test_engine tests/test_engine.cpp)
target_link_libraries(test_engine PRIVATE archivero_core)

add_executable(test_prng tests/test_prng.cpp)
target_link_libraries(test_prng PRIVATE archivero_core)

enable_testing()
add_test(NAME engine_roundtrip COMMAND test_engine $<TARGET_FILE:archivero>)
