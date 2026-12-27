include("${CMAKE_CURRENT_LIST_DIR}/fatfs.cmake")
set_source_files_properties("${ffdir}/ff.c" PROPERTIES COMPILE_OPTIONS "-Os")
target_include_directories(pet_vga PRIVATE "${ffdir}")
target_sources(pet_vga PRIVATE "${ffdir}/ff.c" "${CMAKE_CURRENT_LIST_DIR}/ff_oem.c" "${CMAKE_CURRENT_LIST_DIR}/disk.c"
    "${CMAKE_CURRENT_LIST_DIR}/../core/storage.c")
