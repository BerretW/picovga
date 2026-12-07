cmake_minimum_required(VERSION 3.13)

if(NOT DEFINED PICO_BOARD AND NOT DEFINED ENV{PICO_BOARD})
    set(PICO_BOARD waveshare_rp2040_zero CACHE STRING "Pico target board")
endif()

if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake")
    include("${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake")
elseif(DEFINED PICO_SDK_PATH)
    include("${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
elseif(DEFINED ENV{PICO_SDK_PATH})
    include("$ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake")
else()
    message(FATAL_ERROR "Chybi pico_sdk_import.cmake nebo PICO_SDK_PATH!")
endif()

project(bus_monitor C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

add_executable(bus_monitor
    main.c
)

pico_generate_pio_header(bus_monitor ${CMAKE_CURRENT_LIST_DIR}/bus_mon.pio)

# Povoleni virtualniho COM portu pres USB-C, UART vypnuty (GP0/GP1 jsou data)
pico_enable_stdio_usb(bus_monitor 1)
pico_enable_stdio_uart(bus_monitor 0)

target_link_libraries(bus_monitor
    pico_stdlib
    pico_multicore
    hardware_pio
)

pico_add_extra_outputs(bus_monitor)