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
add_library(stm32_prog_lib STATIC
    lib/omni_stm32_sdk.h
    lib/stm32_prog_engine.h
    lib/stm32_prog_engine.c
    lib/transport/zproto_defs.h
    lib/transport/ztransport.h
    lib/transport/ztransport.c
    lib/gpio/wiegand_gpio.h
    lib/gpio/wiegand_gpio.c
    lib/jtag/swd.h
    lib/jtag/swd.c
    lib/jtag/jlayer.h
    lib/jtag/jlayer.c
    lib/jtag/jtag_prog.h
    lib/jtag/jtag_prog.c
    lib/jtag/sjtag.h
    lib/jtag/sjtag.c
)

target_include_directories(stm32_prog_lib PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/lib"
)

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
    target_compile_definitions(stm32_prog_lib PUBLIC WIN32)
    if(MSVC)
        target_compile_definitions(stm32_prog_lib PUBLIC _CRT_SECURE_NO_WARNINGS)
        target_compile_options(stm32_prog_lib PRIVATE /W4)
        target_compile_options(stm32_programmer_gui PRIVATE /W4)
    else()
        target_compile_options(stm32_prog_lib PRIVATE -Wall -Wextra)
        target_compile_options(stm32_programmer_gui PRIVATE -Wall -Wextra)
    endif()
    target_link_libraries(stm32_prog_lib PUBLIC ws2_32)
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(stm32_prog_lib PUBLIC LINUX)
    endif()
    find_package(Threads REQUIRED)
    target_compile_options(stm32_prog_lib PRIVATE -Wall -Wextra)
    target_compile_options(stm32_programmer_gui PRIVATE -Wall -Wextra)
    target_link_libraries(stm32_prog_lib PUBLIC Threads::Threads m)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
