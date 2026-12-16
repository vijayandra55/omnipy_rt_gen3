cmake_minimum_required(VERSION 3.16)
project(omni_serial_terminal LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

# Self-contained Serial / RS485 / Z-Protocol C11 library (zero external repo deps)
add_subdirectory(lib)

add_executable(omni_serial_terminal
    serial_port_driver.h
    serial_port_driver.c
    custom_app_hooks.h
    custom_app_hooks.c
    serial_worker.hpp
    serial_worker.cpp
    terminal_view.hpp
    terminal_view.cpp
    mainwindow.hpp
    mainwindow.cpp
    main.cpp
)

target_include_directories(omni_serial_terminal PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(omni_serial_terminal PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    omni_serial_lib
)

if(WIN32)
    target_compile_definitions(omni_serial_terminal PRIVATE WIN32)
    if(MSVC)
        target_compile_definitions(omni_serial_terminal PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(omni_serial_terminal PRIVATE /W4)
    else()
        target_compile_options(omni_serial_terminal PRIVATE -Wall -Wextra)
    endif()
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(omni_serial_terminal PRIVATE LINUX)
    endif()
    target_compile_options(omni_serial_terminal PRIVATE -Wall -Wextra)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
