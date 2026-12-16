cmake_minimum_required(VERSION 3.16)
project(stm32_programmer_cli LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Self-contained STM32 programmer C11 library (zero external repo dependencies)
add_subdirectory(lib)

add_executable(stm32_programmer_cli
    main.c
)

target_include_directories(stm32_programmer_cli PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(stm32_programmer_cli PRIVATE
    stm32_prog_lib
)

if(WIN32)
    target_compile_definitions(stm32_programmer_cli PRIVATE WIN32)
    if(MSVC)
        target_compile_definitions(stm32_programmer_cli PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(stm32_programmer_cli PRIVATE /W4)
    else()
        target_compile_options(stm32_programmer_cli PRIVATE -Wall -Wextra -Werror)
    endif()
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(stm32_programmer_cli PRIVATE LINUX)
    endif()
    target_compile_options(stm32_programmer_cli PRIVATE -Wall -Wextra -Werror)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
