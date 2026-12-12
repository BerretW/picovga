cmake_minimum_required(VERSION 3.13)

if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake")
    include("${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake")
elseif(DEFINED PICO_SDK_PATH)
    include("${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
elseif(DEFINED ENV{PICO_SDK_PATH})
    include("$ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake")
else()
    message(FATAL_ERROR "Chybi pico_sdk_import.cmake nebo PICO_SDK_PATH!")
endif()

project(acia_usb C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

add_executable(acia_usb main.c acia.c)
target_include_directories(acia_usb PRIVATE ${CMAKE_CURRENT_LIST_DIR})
pico_generate_pio_header(acia_usb ${CMAKE_CURRENT_LIST_DIR}/bus.pio)

# Use the SDK's CDC descriptors, but service TinyUSB explicitly on core 0.
target_compile_definitions(acia_usb PRIVATE
    PICO_STDIO_USB_USE_DEFAULT_DESCRIPTORS=1
    PICO_ENABLE_USB_RESET_VIA_VENDOR_INTERFACE=0
    USBD_PRODUCT="Pico ACIA"
)
pico_enable_stdio_usb(acia_usb 0)
pico_enable_stdio_uart(acia_usb 0)
target_link_libraries(acia_usb
    pico_stdlib
    pico_multicore
    pico_stdio_usb
    tinyusb_device
    hardware_pio
    hardware_dma
    hardware_clocks
    hardware_vreg
)
pico_add_extra_outputs(acia_usb)
pico_set_binary_type(acia_usb copy_to_ram)
