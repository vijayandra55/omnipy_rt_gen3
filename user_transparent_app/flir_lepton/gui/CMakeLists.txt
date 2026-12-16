cmake_minimum_required(VERSION 3.16)
project(flir_thermal_gui LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

get_filename_component(OMNI_LIB_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../user_transparent_lib" ABSOLUTE)
get_filename_component(COMMON_DIR    "${CMAKE_CURRENT_SOURCE_DIR}/../../common" ABSOLUTE)

if(NOT TARGET omni_transparent)
    add_subdirectory("${OMNI_LIB_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/omni_transparent_build")
endif()

add_executable(flir_thermal_gui
    flir_spi_i2c_driver.h
    flir_spi_i2c_driver.c
    "${COMMON_DIR}/thermal_utils.c"
    thermal_worker.hpp
    thermal_worker.cpp
    thermal_canvas.hpp
    thermal_canvas.cpp
    mainwindow.hpp
    mainwindow.cpp
    main.cpp
)

target_include_directories(flir_thermal_gui PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${COMMON_DIR}"
)

target_link_libraries(flir_thermal_gui PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    omni_transparent
)

if(WIN32)
    target_compile_definitions(flir_thermal_gui PRIVATE WIN32)
    if(MSVC)
        target_compile_definitions(flir_thermal_gui PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(flir_thermal_gui PRIVATE /W4)
    else()
        target_compile_options(flir_thermal_gui PRIVATE -Wall -Wextra)
    endif()
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(flir_thermal_gui PRIVATE LINUX)
    endif()
    target_compile_options(flir_thermal_gui PRIVATE -Wall -Wextra)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
