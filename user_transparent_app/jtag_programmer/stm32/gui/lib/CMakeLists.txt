cmake_minimum_required(VERSION 3.12)
project(stm32_prog_lib LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(stm32_prog_lib STATIC
    omni_stm32_sdk.h
    stm32_prog_engine.h
    stm32_prog_engine.c
    transport/zproto_defs.h
    transport/ztransport.h
    transport/ztransport.c
    gpio/wiegand_gpio.h
    gpio/wiegand_gpio.c
    jtag/swd.h
    jtag/swd.c
    jtag/jlayer.h
    jtag/jlayer.c
    jtag/jtag_prog.h
    jtag/jtag_prog.c
    jtag/sjtag.h
    jtag/sjtag.c
)

target_include_directories(stm32_prog_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

if(WIN32)
    target_compile_definitions(stm32_prog_lib PUBLIC WIN32)
    if(MSVC)
        target_compile_definitions(stm32_prog_lib PUBLIC _CRT_SECURE_NO_WARNINGS)
        target_compile_options(stm32_prog_lib PRIVATE /W4)
    else()
        target_compile_options(stm32_prog_lib PRIVATE -Wall -Wextra)
    endif()
    target_link_libraries(stm32_prog_lib PUBLIC ws2_32)
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(stm32_prog_lib PUBLIC LINUX)
    endif()
    find_package(Threads REQUIRED)
    target_compile_options(stm32_prog_lib PRIVATE -Wall -Wextra)
    target_link_libraries(stm32_prog_lib PUBLIC Threads::Threads m)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
