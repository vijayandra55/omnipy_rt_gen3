cmake_minimum_required(VERSION 3.16)
project(omni_jtag_programmer_gui LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

get_filename_component(OMNI_LIB_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../user_transparent_lib" ABSOLUTE)

if(NOT TARGET omni_transparent)
    add_subdirectory("${OMNI_LIB_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/omni_transparent_build")
endif()

add_executable(omni_jtag_programmer_gui
    worker.hpp
    worker.cpp
    mainwindow.hpp
    mainwindow.cpp
    main.cpp
)

target_include_directories(omni_jtag_programmer_gui PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(omni_jtag_programmer_gui PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    omni_transparent
)

if(WIN32)
    target_compile_definitions(omni_jtag_programmer_gui PRIVATE WIN32)
    if(MSVC)
        target_compile_definitions(omni_jtag_programmer_gui PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(omni_jtag_programmer_gui PRIVATE /W4)
    else()
        target_compile_options(omni_jtag_programmer_gui PRIVATE -Wall -Wextra)
    endif()
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(omni_jtag_programmer_gui PRIVATE LINUX)
    endif()
    target_compile_options(omni_jtag_programmer_gui PRIVATE -Wall -Wextra)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
