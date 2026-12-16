cmake_minimum_required(VERSION 3.12)
project(omni_flir_lib LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(omni_flir_lib STATIC
    omni_transparent.h
    transport/zproto_defs.h
    transport/ztransport.h
    transport/ztransport.c
    gpio/wiegand_gpio.h
    gpio/wiegand_gpio.c
    i2c/i2c_common.h
    i2c/i2c_common.c
    i2c/i2c1/i2c1.h
    i2c/i2c1/i2c1.c
    spi/spi_common.h
    spi/spi_common.c
    spi/spi3/spi3.h
    spi/spi3/spi3.c
    thermal_utils.h
    thermal_utils.c
)

target_include_directories(omni_flir_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

if(WIN32)
    target_compile_definitions(omni_flir_lib PUBLIC WIN32)
    if(MSVC)
        target_compile_definitions(omni_flir_lib PUBLIC _CRT_SECURE_NO_WARNINGS)
        target_compile_options(omni_flir_lib PRIVATE /W4)
    else()
        target_compile_options(omni_flir_lib PRIVATE -Wall -Wextra)
    endif()
    target_link_libraries(omni_flir_lib PUBLIC ws2_32)
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(omni_flir_lib PUBLIC LINUX)
    endif()
    find_package(Threads REQUIRED)
    target_compile_options(omni_flir_lib PRIVATE -Wall -Wextra)
    target_link_libraries(omni_flir_lib PUBLIC Threads::Threads m)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
