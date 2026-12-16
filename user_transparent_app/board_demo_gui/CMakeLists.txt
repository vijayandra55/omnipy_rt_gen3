cmake_minimum_required(VERSION 3.16)
project(board_demo_gui LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

# Self-contained LED / Relay K1 / Buzzer / Z-Protocol C11 library (zero external repo deps)
add_subdirectory(lib)

add_executable(board_demo_gui
    dance_worker.hpp
    dance_worker.cpp
    board_visualizer.hpp
    board_visualizer.cpp
    mainwindow.hpp
    mainwindow.cpp
    main.cpp
)

target_include_directories(board_demo_gui PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(board_demo_gui PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    omni_board_demo_lib
)

if(WIN32)
    target_compile_definitions(board_demo_gui PRIVATE WIN32)
    if(MSVC)
        target_compile_definitions(board_demo_gui PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(board_demo_gui PRIVATE /W4)
    else()
        target_compile_options(board_demo_gui PRIVATE -Wall -Wextra)
    endif()
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(board_demo_gui PRIVATE LINUX)
    endif()
    target_compile_options(board_demo_gui PRIVATE -Wall -Wextra)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
