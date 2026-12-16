cmake_minimum_required(VERSION 3.16)
project(stm32_programmer_gui LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

# Self-contained STM32 programmer C11 library (zero external repo dependencies)
add_subdirectory(lib)

add_executable(stm32_programmer_gui
    programmer_worker.hpp
    programmer_worker.cpp
    mainwindow.hpp
    mainwindow.cpp
    main.cpp
)

target_include_directories(stm32_programmer_gui PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(stm32_programmer_gui PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    stm32_prog_lib
)

if(WIN32)
    target_compile_definitions(stm32_programmer_gui PRIVATE WIN32)
    if(MSVC)
        target_compile_definitions(stm32_programmer_gui PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(stm32_programmer_gui PRIVATE /W4)
    else()
        target_compile_options(stm32_programmer_gui PRIVATE -Wall -Wextra)
    endif()
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(stm32_programmer_gui PRIVATE LINUX)
    endif()
    target_compile_options(stm32_programmer_gui PRIVATE -Wall -Wextra)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
