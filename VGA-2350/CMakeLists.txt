cmake_minimum_required(VERSION 3.13)

if(NOT DEFINED PICO_BOARD AND NOT DEFINED ENV{PICO_BOARD})
    set(PICO_BOARD olimex_rp2350_xxl CACHE STRING "Pico target board")
endif()

if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake")
    include("${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake")
elseif(DEFINED PICO_SDK_PATH)
    include("${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
elseif(DEFINED ENV{PICO_SDK_PATH})
    include("$ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake")
else()
    message(FATAL_ERROR "Chybi pico_sdk_import.cmake nebo promenna prostredi PICO_SDK_PATH!")
endif()

project(pet_vga_2350 C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

if(NOT PICO_BOARD STREQUAL "olimex_rp2350_xxl")
    message(FATAL_ERROR "VGA-2350 requires PICO_BOARD=olimex_rp2350_xxl")
endif()

set(PICOVGA_RENDER_PROFILE_PIN "" CACHE STRING
    "Optional spare GPIO for scanline renderer timing pulses")
option(PICOVGA_READ_DIAGNOSTIC "Return a fixed value for bus read diagnostics" OFF)
option(PICOVGA_DMA_DIAGNOSTIC "Show DMA bus read diagnostics on screen" OFF)
option(PICOVGA_IGNORE_BUS_RESET "Ignore the external bus reset input for testing" OFF)
if(PICOVGA_READ_DIAGNOSTIC AND PICOVGA_DMA_DIAGNOSTIC)
    message(FATAL_ERROR "Select only one bus read diagnostic")
endif()

add_executable(pet_vga
    main.c
    hardware/board.c
    hardware/bus.c
    hardware/status_led.c
    hardware/vga.c
    core/registers.c
    core/video_memory.c
    core/terminal.c
    core/sprites.c
    graphics/renderer.c
    graphics/vga_pixels.c
)

target_include_directories(pet_vga PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

if(PICOVGA_READ_DIAGNOSTIC)
    target_compile_definitions(pet_vga PRIVATE PICOVGA_READ_DIAGNOSTIC=1)
endif()
if(PICOVGA_DMA_DIAGNOSTIC)
    target_compile_definitions(pet_vga PRIVATE PICOVGA_DMA_DIAGNOSTIC=1)
endif()
if(PICOVGA_IGNORE_BUS_RESET)
    target_compile_definitions(pet_vga PRIVATE PICOVGA_IGNORE_BUS_RESET=1)
endif()

if(NOT PICOVGA_RENDER_PROFILE_PIN STREQUAL "")
    if(NOT PICOVGA_RENDER_PROFILE_PIN MATCHES "^[0-9]+$")
        message(FATAL_ERROR "PICOVGA_RENDER_PROFILE_PIN must be a GPIO number")
    endif()
    target_compile_definitions(pet_vga PRIVATE
        PICOVGA_RENDER_PROFILE_PIN=${PICOVGA_RENDER_PROFILE_PIN})
endif()

pico_generate_pio_header(pet_vga ${CMAKE_CURRENT_LIST_DIR}/vga.pio)
pico_generate_pio_header(pet_vga ${CMAKE_CURRENT_LIST_DIR}/bus_65c02.pio)

# Vypnuti UART i USB stdio
pico_enable_stdio_uart(pet_vga 0)
pico_enable_stdio_usb(pet_vga 0)

target_link_libraries(pet_vga
    pico_stdlib
    pico_multicore
    hardware_pio
    hardware_dma
    hardware_clocks
    hardware_pwm
    hardware_vreg
)

pico_add_extra_outputs(pet_vga)
pico_set_binary_type(pet_vga copy_to_ram)