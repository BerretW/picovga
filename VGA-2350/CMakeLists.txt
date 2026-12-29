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

if(NOT PICO_BOARD STREQUAL "olimex_rp2350_xxl" AND NOT PICO_BOARD STREQUAL "pimoroni_pga2350"
   AND NOT PICO_BOARD STREQUAL "waveshare_rp2040_zero")
    message(FATAL_ERROR
        "PicoVGA requires olimex_rp2350_xxl, pimoroni_pga2350 or waveshare_rp2040_zero")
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
    core/registers.c
    core/video_memory.c
    core/terminal.c
    core/sprites.c
    core/text_palette.c
    core/layers.c
    graphics/renderer.c
    graphics/vga_pixels.c
)

target_include_directories(pet_vga PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

# Nothing allocates dynamically; the SRAM goes to the frame and layer buffers.
target_compile_definitions(pet_vga PRIVATE PICO_HEAP_SIZE=0)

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

# All boards build the same core and graphics; only the drivers differ.
if(PICO_BOARD STREQUAL "waveshare_rp2040_zero")
    if(PICOVGA_READ_DIAGNOSTIC OR PICOVGA_DMA_DIAGNOSTIC OR PICOVGA_IGNORE_BUS_RESET)
        message(FATAL_ERROR "Bus diagnostic options are available on RP2350 boards only")
    endif()
    target_compile_definitions(pet_vga PRIVATE PICOVGA_RP2040)
    target_sources(pet_vga PRIVATE
        hardware/board_rp2040.c
        hardware/bus_rp2040.c
        hardware/status_led_rp2040.c
        hardware/vga_rp2040.c
        core/no_devices.c
    )
    foreach(program vga bus_65c02)
        configure_file("${CMAKE_CURRENT_SOURCE_DIR}/${program}_rp2040.pio"
                       "${CMAKE_CURRENT_BINARY_DIR}/${program}.pio" COPYONLY)
        pico_generate_pio_header(pet_vga "${CMAKE_CURRENT_BINARY_DIR}/${program}.pio")
    endforeach()
else()
    # Core 0 can take bus/audio interrupts inside FatFs. Reserve all scratch Y
    # for its stack; core 1 keeps its own scratch X scanout stack.
    target_compile_definitions(pet_vga PRIVATE PICO_STACK_SIZE=0x1000)
    target_sources(pet_vga PRIVATE
        hardware/board.c
        hardware/bus.c
        hardware/status_led.c
        hardware/vga.c
        hardware/audio.c
        hardware/sd_spi.c
        core/synth.c
    )
    target_link_libraries(pet_vga hardware_spi)
    include(storage/storage.cmake)
    pico_add_linker_script_override_path(pet_vga "${CMAKE_CURRENT_SOURCE_DIR}/link"
        FILES section_copy_to_ram_rodata.incl)
    if(PICO_BOARD STREQUAL "pimoroni_pga2350")
        target_compile_definitions(pet_vga PRIVATE PICOVGA_PGA2350)
    endif()

    # Assemble the same GPIO constants that the C driver uses.
    set(pin_header "${CMAKE_CURRENT_SOURCE_DIR}/boards/${PICO_BOARD}.h")
    foreach(program vga bus_65c02)
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/${program}.pio")
        set(output "${CMAKE_CURRENT_BINARY_DIR}/${program}.pio")
        add_custom_command(OUTPUT "${output}"
            COMMAND "${CMAKE_C_COMPILER}" -E -P -x c -imacros "${pin_header}" "${source}" -o "${output}"
            DEPENDS "${source}" "${pin_header}" VERBATIM)
        if(program STREQUAL "vga")
            add_library(vga_pio INTERFACE)
            pico_generate_pio_header(vga_pio "${output}")
            target_link_libraries(pet_vga vga_pio)
        else()
            pico_generate_pio_header(pet_vga "${output}")
        endif()
    endforeach()
endif()

pico_set_program_version(pet_vga "A7-1024Tiles")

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

if(PICO_BOARD STREQUAL "pimoroni_pga2350")
    add_executable(pga2350_av_test av_test.c hardware/vga.c graphics/vga_pixels.c)
    target_compile_definitions(pga2350_av_test PRIVATE PICOVGA_PGA2350 PICOVGA_AV_TEST)
    target_link_libraries(pga2350_av_test vga_pio pico_stdlib pico_multicore
        hardware_clocks hardware_pwm hardware_dma hardware_pio)
    pico_enable_stdio_uart(pga2350_av_test 0)
    pico_enable_stdio_usb(pga2350_av_test 0)
    pico_set_binary_type(pga2350_av_test copy_to_ram)
    pico_add_extra_outputs(pga2350_av_test)
endif()