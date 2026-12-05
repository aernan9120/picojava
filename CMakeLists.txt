# PicoJVM firmware for the ClockworkPi PicoCalc with a Waveshare RP2350B-Plus-W.
#
#   mkdir build-pico && cd build-pico
#   cmake .. -DPICO_SDK_PATH=~/pico-sdk
#   make -j
#
# Produces picojvm.uf2 (works with uf2loader: put it in /pico2-apps on the SD card).

cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards)
set(PICO_BOARD waveshare_rp2350b_plus_w CACHE STRING "Board")
set(PICO_PLATFORM rp2350-arm-s CACHE STRING "Platform")

if (NOT PICO_SDK_PATH AND DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
if (NOT PICO_SDK_PATH)
    set(PICO_SDK_PATH $ENV{HOME}/pico-sdk)
endif()
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(picojvm C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

find_package(Java COMPONENTS Development REQUIRED)
find_package(Python3 REQUIRED)

# ---- Java runtime library -> rt_image.c + picocalc-rt.jar ----
file(GLOB_RECURSE RT_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/runtime/src/*.java)
set(RT_CLASSES ${CMAKE_CURRENT_BINARY_DIR}/rt)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/rt_image.c ${CMAKE_CURRENT_BINARY_DIR}/picocalc-rt.jar
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${RT_CLASSES}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${RT_CLASSES}
    COMMAND ${Java_JAVAC_EXECUTABLE} -nowarn -Xlint:-options -source 8 -target 8 -encoding UTF-8
            -bootclasspath ${RT_CLASSES} -d ${RT_CLASSES} ${RT_SOURCES}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_LIST_DIR}/tools/mkrt.py ${RT_CLASSES}
            ${CMAKE_CURRENT_BINARY_DIR}/rt_image.c ${CMAKE_CURRENT_BINARY_DIR}/picocalc-rt.jar
    DEPENDS ${RT_SOURCES} ${CMAKE_CURRENT_LIST_DIR}/tools/mkrt.py
    COMMENT "Compiling Java runtime library"
)

file(GLOB VM_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/src/vm/*.c)
file(GLOB JC_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/src/jc/*.c)
list(FILTER JC_SOURCES EXCLUDE REGEX ".*jc_host\\.c$")

add_executable(picojvm
    ${VM_SOURCES}
    ${CMAKE_CURRENT_BINARY_DIR}/rt_image.c
    src/platform/font_data.c
    src/platform/pico/platform_pico.c
    src/platform/pico/lcd.c
    src/platform/pico/term.c
    src/platform/pico/keyboard.c
    src/platform/pico/sdcard.c
    src/platform/pico/fs_fatfs.c
    src/platform/pico/psram.c
    src/platform/pico/xram.c
    src/platform/pico/audio.c
    src/platform/pico/main_pico.c
    src/platform/pico/diag.c
    src/launcher/classinfo.c
    ${JC_SOURCES}
    src/ide/ide.c
    third_party/fatfs/ff.c
    third_party/fatfs/ffunicode.c
)

pico_generate_pio_header(picojvm ${CMAKE_CURRENT_LIST_DIR}/src/platform/pico/xram.pio)

target_include_directories(picojvm PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
    ${CMAKE_CURRENT_LIST_DIR}/src/platform
    ${CMAKE_CURRENT_LIST_DIR}/third_party/fatfs
)

set(PJVM_EXTRA_DEFS "" CACHE STRING "extra compile definitions (diagnostic builds)")
target_compile_definitions(picojvm PRIVATE ${PJVM_EXTRA_DEFS}
    PJVM_PICO=1
    PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0
    PICO_STDIO_USB_STDOUT_TIMEOUT_US=1000
    PICO_USE_MALLOC_MUTEX=1
    PICO_MALLOC_PANIC=0
)
# the Waveshare RP2350B-Plus-W wires the Pico header pins 31/32 (GP26/GP27 on a
# Pico, the PicoCalc's audio lines) to GPIO40/41
if (PICO_BOARD STREQUAL "waveshare_rp2350b_plus_w")
    target_compile_definitions(picojvm PRIVATE PJVM_AUDIO_PIN_L=40 PJVM_AUDIO_PIN_R=41)
endif()
target_compile_options(picojvm PRIVATE -O2 -Wall -Wno-unused-parameter -Wno-unused-function)

target_link_libraries(picojvm
    pico_stdlib
    pico_multicore
    pico_sync
    hardware_spi
    hardware_i2c
    hardware_pwm
    hardware_adc
    hardware_dma
    hardware_pio
    hardware_watchdog
    hardware_clocks
    hardware_vreg
    hardware_exception
)

# full newlib printf: correct %e/%g/%f formatting (used by Double.toString / String.format)
pico_set_printf_implementation(picojvm compiler)
pico_enable_stdio_usb(picojvm 1)
pico_enable_stdio_uart(picojvm 0)

pico_set_program_name(picojvm "PicoJVM")
pico_set_program_description(picojvm "Java Virtual Machine for the PicoCalc")
pico_set_program_version(picojvm "0.9.7")

pico_add_extra_outputs(picojvm)

# RP2040 build (untested): cmake .. -DPICO_BOARD=pico -DPICO_PLATFORM=rp2040
# also writes picojvm-rp2040.uf2
if (PICO_PLATFORM STREQUAL "rp2040")
    add_custom_command(TARGET picojvm POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy picojvm.uf2 picojvm-rp2040.uf2
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
endif()

# ---- stand-alone LCD test firmware (diagnostics) ----
add_executable(lcdtest src/platform/pico/lcdtest.c src/platform/pico/lcd.c src/platform/pico/diag.c src/platform/font_data.c)
target_include_directories(lcdtest PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src ${CMAKE_CURRENT_LIST_DIR}/src/platform)
target_compile_definitions(lcdtest PRIVATE PJVM_PICO=1 PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0)
target_link_libraries(lcdtest pico_stdlib pico_sync hardware_spi hardware_exception)
pico_enable_stdio_usb(lcdtest 1)
pico_enable_stdio_uart(lcdtest 0)
pico_add_extra_outputs(lcdtest)
