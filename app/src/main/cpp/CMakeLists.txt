cmake_minimum_required(VERSION 3.22.1)
project("lumen_native")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(LUMEN_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_library(
    lumen_native
    SHARED
    lumen_jni.cpp
    nativeinput.cpp
    ${LUMEN_SRC_DIR}/vm.cpp
    ${LUMEN_SRC_DIR}/programfile.cpp
    ${LUMEN_SRC_DIR}/helpers.cpp
    ${LUMEN_SRC_DIR}/vmfuncmap.cpp
    ${LUMEN_SRC_DIR}/tokenizer.cpp
    ${LUMEN_SRC_DIR}/compiler.cpp
    ${LUMEN_SRC_DIR}/compiler_math.cpp
    ${LUMEN_SRC_DIR}/disassembler.cpp
)

target_include_directories(
    lumen_native PRIVATE
    ${LUMEN_SRC_DIR}
)

target_compile_options(lumen_native PRIVATE -Wall -Wextra)

target_link_options(lumen_native PRIVATE -Wl,-z,max-page-size=16384)

find_library(log-lib log)

target_link_libraries(
    lumen_native
    ${log-lib}
)