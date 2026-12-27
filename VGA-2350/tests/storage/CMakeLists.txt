cmake_minimum_required(VERSION 3.16)
project(storage_test C)
set(CMAKE_C_STANDARD 11)
include("../../storage/fatfs.cmake")
add_library(storage_test SHARED fake_sd.c ../../core/storage.c ../../storage/disk.c "${ffdir}/ff.c" ../../storage/ff_oem.c)
target_sources(storage_test PRIVATE fake_bus.c
    ../../core/registers.c ../../core/terminal.c ../../core/sprites.c
    ../../core/video_memory.c ../../core/text_palette.c ../../core/layers.c
    ../../graphics/vga_pixels.c)
target_include_directories(storage_test PRIVATE "${ffdir}" "${CMAKE_CURRENT_SOURCE_DIR}" ../..)
set_target_properties(storage_test PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
enable_testing()
add_test(NAME storage COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_storage.py"
    "$<TARGET_FILE:storage_test>")
