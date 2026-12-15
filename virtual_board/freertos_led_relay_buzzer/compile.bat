@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ============================================================================
REM compile.bat - Native Windows Build for FreeRTOS STM32F429 Firmware
REM ============================================================================
REM Builds bin\user_app.elf, .bin, .hex, .lss, and .sym directly using
REM arm-none-eabi-gcc (no WSL or GNU make required on Windows!).
REM
REM Usage:
REM   compile.bat            Build firmware
REM   compile.bat clean      Clean bin\ and rebuild
REM ============================================================================

set "PROJ_DIR=%~dp0"
if "%PROJ_DIR:~-1%"=="\" set "PROJ_DIR=%PROJ_DIR:~0,-1%"
cd /d "%PROJ_DIR%"

if /I "%~1"=="clean" (
    echo === Cleaning bin\ ===
    if exist bin rmdir /S /Q bin
)

REM Resolve arm-none-eabi-gcc.exe in priority order:
REM   1. Local portable toolchain installed by ..\setup_tools.bat
REM   2. System PATH
REM   3. Standard Arm GNU Toolchain Program Files install
set "ARM_BIN="
if exist "..\toolchain\arm-gnu-toolchain\bin\arm-none-eabi-gcc.exe" (
    set "ARM_BIN=%PROJ_DIR%\..\toolchain\arm-gnu-toolchain\bin"
)
if not defined ARM_BIN (
    where arm-none-eabi-gcc.exe >nul 2>&1
    if not errorlevel 1 (
        for /f "delims=" %%P in ('where arm-none-eabi-gcc.exe') do (
            set "ARM_BIN=%%~dpP"
            goto :arm_found
        )
    )
)
if not defined ARM_BIN (
    for /D %%D in ("C:\Program Files (x86)\Arm GNU Toolchain*") do (
        if exist "%%~fD\bin\arm-none-eabi-gcc.exe" set "ARM_BIN=%%~fD\bin"
        for /D %%V in ("%%~fD\*") do (
            if exist "%%~fV\bin\arm-none-eabi-gcc.exe" set "ARM_BIN=%%~fV\bin"
        )
    )
)
if not defined ARM_BIN (
    for /D %%D in ("C:\Program Files\Arm GNU Toolchain*") do (
        if exist "%%~fD\bin\arm-none-eabi-gcc.exe" set "ARM_BIN=%%~fD\bin"
        for /D %%V in ("%%~fD\*") do (
            if exist "%%~fV\bin\arm-none-eabi-gcc.exe" set "ARM_BIN=%%~fV\bin"
        )
    )
)

:arm_found
if not defined ARM_BIN (
    echo [ERROR] arm-none-eabi-gcc.exe not found!
    echo         Run ..\setup_tools.bat [zero-admin local install] or ..\..\tools\install_tools.bat
    exit /b 1
)
if "%ARM_BIN:~-1%"=="\" set "ARM_BIN=%ARM_BIN:~0,-1%"

set "CC=%ARM_BIN%\arm-none-eabi-gcc.exe"
set "OBJCOPY=%ARM_BIN%\arm-none-eabi-objcopy.exe"
set "OBJDUMP=%ARM_BIN%\arm-none-eabi-objdump.exe"
set "SIZE=%ARM_BIN%\arm-none-eabi-size.exe"
set "NM=%ARM_BIN%\arm-none-eabi-nm.exe"

if not defined OPT_LEVEL set "OPT_LEVEL=-O1"
set "MCU_FLAGS=-mcpu=cortex-m4 -mthumb"
set "CFLAGS=%MCU_FLAGS% %OPT_LEVEL% -g3 -std=gnu11 -DSTM32F429xx -ffreestanding -fno-builtin -ffunction-sections -fdata-sections -Wall -Wextra -Wno-unused-parameter"
set "INCLUDES=-I. -Ibsp -Isrc -Ifreertos/include -Ifreertos/portable/GCC/ARM_CM3"
set "LDFLAGS=%MCU_FLAGS% -nostdlib -Wl,--gc-sections -Wl,--build-id=none"

if not exist bin mkdir bin

echo === Compiling FreeRTOS STM32F429 firmware with %CC% ===

set "OBJS="
for %%F in (
    bsp\startup_stm32f429.c
    bsp\board_bsp.c
    freertos\list.c
    freertos\queue.c
    freertos\tasks.c
    freertos\timers.c
    freertos\event_groups.c
    freertos\portable\GCC\ARM_CM3\port.c
    freertos\portable\MemMang\heap_4.c
    src\main.c
) do (
    echo   CC %%F
    "%CC%" %CFLAGS% %INCLUDES% -c "%%F" -o "bin\%%~nF.o"
    if errorlevel 1 exit /b 1
    set "OBJS=!OBJS! bin\%%~nF.o"
)

echo   LD bin\user_app.elf
"%CC%" %OBJS% %LDFLAGS% -Wl,-Map=bin\user_app.map -T linker\stm32f429_flash.ld -o bin\user_app.elf
if errorlevel 1 exit /b 1

"%OBJCOPY%" -O ihex bin\user_app.elf bin\user_app.hex
"%OBJCOPY%" -O binary -R .comment bin\user_app.elf bin\user_app.bin
"%OBJDUMP%" -h -S -z bin\user_app.elf > bin\user_app.lss
"%NM%" -n bin\user_app.elf > bin\user_app.sym
"%SIZE%" bin\user_app.elf

echo.
echo Build outputs ready in: %PROJ_DIR%\bin\
dir /B bin\user_app.elf bin\user_app.bin bin\user_app.hex
exit /b 0
