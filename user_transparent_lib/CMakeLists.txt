cmake_minimum_required(VERSION 3.12)
project(omni_transparent C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(OMNI_SOURCES
    lib/transport/ztransport.c
    lib/gpio/wiegand_gpio.c
    lib/uart/usart1/usart1.c
    lib/rs485/usart2/rs485_usart2.c
    lib/relay/relay_k1.c
    lib/spi/spi_common.c
    lib/spi/spi3/spi3.c
    lib/spi/spi4/spi4.c
    lib/i2c/i2c_common.c
    lib/i2c/i2c1/i2c1.c
    lib/i2c/i2c2/i2c2.c
    lib/adc/adc_common.c
    lib/adc/adc1/adc1.c
    lib/adc/adc2/adc2.c
    lib/dac/dac_common.c
    lib/dac/dac1/dac1.c
    lib/dac/dac2/dac2.c
    lib/wiegand/wiegand.c
    lib/jtag/jtag.c
    lib/jtag/swd.c
    lib/jtag/jlayer.c
    lib/jtag/jtag_prog.c
    lib/jtag/sjtag.c
)

add_library(omni_transparent STATIC ${OMNI_SOURCES})
target_include_directories(omni_transparent PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(WIN32)
    target_compile_definitions(omni_transparent PUBLIC WIN32)
    if(MSVC)
        target_compile_definitions(omni_transparent PUBLIC _CRT_SECURE_NO_WARNINGS)
    endif()
    target_link_libraries(omni_transparent PUBLIC ws2_32)
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(omni_transparent PUBLIC LINUX)
    endif()
    find_package(Threads REQUIRED)
    target_link_libraries(omni_transparent PUBLIC Threads::Threads m)
else()
    message(FATAL_ERROR "Unsupported target platform: compile for WIN32 or LINUX")
endif()
