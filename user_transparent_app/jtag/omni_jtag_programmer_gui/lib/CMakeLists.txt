cmake_minimum_required(VERSION 3.12)
project(omni_jtag_prog_lib LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(omni_jtag_prog_lib STATIC
    omni_transparent.h
    transport/zproto_defs.h
    transport/ztransport.h
    transport/ztransport.c
    jtag/jlayer.h
    jtag/jlayer.c
    jtag/jtag_prog.h
    jtag/jtag_prog.c
)

target_include_directories(omni_jtag_prog_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

if(WIN32)
    target_compile_definitions(omni_jtag_prog_lib PUBLIC WIN32)
    if(MSVC)
        target_compile_definitions(omni_jtag_prog_lib PUBLIC _CRT_SECURE_NO_WARNINGS)
        target_compile_options(omni_jtag_prog_lib PRIVATE /W4)
    else()
        target_compile_options(omni_jtag_prog_lib PRIVATE -Wall -Wextra)
    endif()
    target_link_libraries(omni_jtag_prog_lib PUBLIC ws2_32)
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(omni_jtag_prog_lib PUBLIC LINUX)
    endif()
    find_package(Threads REQUIRED)
    target_compile_options(omni_jtag_prog_lib PRIVATE -Wall -Wextra)
    target_link_libraries(omni_jtag_prog_lib PUBLIC Threads::Threads m)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
