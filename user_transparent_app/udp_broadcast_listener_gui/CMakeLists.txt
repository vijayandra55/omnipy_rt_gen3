cmake_minimum_required(VERSION 3.16)
project(udp_broadcast_listener_gui LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

# Self-contained UDP Broadcast Listener & Packet Decoder C11 library
add_subdirectory(lib)

add_executable(udp_broadcast_listener_gui
    listener_worker.hpp
    listener_worker.cpp
    board_io_worker.hpp
    board_io_worker.cpp
    board_indicator_widget.hpp
    board_indicator_widget.cpp
    mainwindow.hpp
    mainwindow.cpp
    main.cpp
)

target_include_directories(udp_broadcast_listener_gui PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(udp_broadcast_listener_gui PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    omni_udp_listener_lib
)

if(WIN32)
    target_compile_definitions(udp_broadcast_listener_gui PRIVATE WIN32)
    if(MSVC)
        target_compile_definitions(udp_broadcast_listener_gui PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(udp_broadcast_listener_gui PRIVATE /W4)
    else()
        target_compile_options(udp_broadcast_listener_gui PRIVATE -Wall -Wextra)
    endif()
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(udp_broadcast_listener_gui PRIVATE LINUX)
    endif()
    target_compile_options(udp_broadcast_listener_gui PRIVATE -Wall -Wextra)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
