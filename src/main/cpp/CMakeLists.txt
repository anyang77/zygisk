cmake_minimum_required(VERSION 3.10.2)

project(zygisk_module)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(cxx REQUIRED CONFIG)

link_libraries(log)
link_libraries(dl)
link_libraries(z)

link_libraries(cxx::cxx)

# xz 解压库（用于解析 gnu_debugdata）
set(XZ_DIR ${CMAKE_CURRENT_SOURCE_DIR}/Aliucord-hook/core/src/main/cpp/xz)
include_directories(${XZ_DIR}/linux/lib/xz ${XZ_DIR}/linux/include/linux ${XZ_DIR}/userspace)

# 编译 LSPlant
set(LSPLANT_BUILD_SHARED OFF CACHE INTERNAL "" FORCE)
add_subdirectory(lsplant_src/lsplant/src/main/jni)

# 编译 example.cpp（使用 Pine ElfImg）
add_library(${CMAKE_PROJECT_NAME} SHARED
    example.cpp
    Aliucord-hook/core/src/main/cpp/elf_img.cpp
    ${XZ_DIR}/linux/lib/xz/xz_crc32.c
    ${XZ_DIR}/linux/lib/xz/xz_crc64.c
    ${XZ_DIR}/linux/lib/xz/xz_dec_bcj.c
    ${XZ_DIR}/linux/lib/xz/xz_dec_lzma2.c
    ${XZ_DIR}/linux/lib/xz/xz_dec_stream.c
)

add_subdirectory(Dobby)

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE dobby_static lsplant_static)