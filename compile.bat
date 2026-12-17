@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ============================================================================
REM OmniPy RT Gen3 (omnipy_rt_gen3) - Full Repository Build Script (Windows)
REM ============================================================================
REM Compiles every buildable component in the repository on Windows 10 / 11:
REM   * Full Build Mode (default when MSYS2 UCRT64 from tools\install_tools.bat
REM     is detected): compiles ALL 35+ targets natively for Windows via MSYS2
REM     UCRT64 (user_transparent_lib + tests, 17 C CLI apps, omni_sjtag_bridge,
REM     stm32_programmer_cli, 7 standalone libs, stm32_remote_jtag, cli_jtag,
REM     all 6 Qt6/Qt5 desktop GUIs, and all 4 STM32F429 ARM firmware samples).
REM   * Native Windows Fallback Mode (when MSYS2 is not installed, or --native):
REM     compiles all CMake targets (user_transparent_lib, stm32_programmer_cli,
REM     and all 6 Qt GUIs via MSVC/MinGW + CMake) and all 4 STM32F429 firmware
REM     samples natively with arm-none-eabi-gcc.exe (no WSL or make required).
REM
REM Usage:
REM   compile.bat                 Incremental build of all components
REM   compile.bat clean           Clean all artifacts and rebuild everything
REM   compile.bat --clean-only    Clean all build artifacts without building
REM   compile.bat --no-qt         Skip the 6 Qt6 / Qt5 desktop GUIs
REM   compile.bat --no-arm        Skip the 4 STM32F429 ARM firmware samples
REM   compile.bat --no-test       Compile tests without executing them
REM   compile.bat --cmake         Also build CMake targets (cmake-build-release)
REM   compile.bat -j 4            Set parallel build job count
REM   compile.bat --keep-going    Continue remaining targets if one fails
REM   compile.bat --native        Force native CMake + ARM GCC mode (skip MSYS2)
REM   compile.bat --help          Show this help message
REM ============================================================================

set "REPO_ROOT=%~dp0"
if "%REPO_ROOT:~-1%"=="\" set "REPO_ROOT=%REPO_ROOT:~0,-1%"

set "DO_CLEAN=0"
set "CLEAN_ONLY=0"
set "BUILD_QT=1"
set "BUILD_ARM=1"
set "RUN_TESTS=1"
set "BUILD_CMAKE=0"
set "KEEP_GOING=0"
set "FORCE_NATIVE=0"
set "JOBS=%NUMBER_OF_PROCESSORS%"
if not defined JOBS set "JOBS=4"
set "BASH_ARGS="

:parse_args
if "%~1"=="" goto :args_done
if /I "%~1"=="clean"        ( set "DO_CLEAN=1"     & set "BASH_ARGS=!BASH_ARGS! --clean"      & shift & goto :parse_args )
if /I "%~1"=="--clean"      ( set "DO_CLEAN=1"     & set "BASH_ARGS=!BASH_ARGS! --clean"      & shift & goto :parse_args )
if /I "%~1"=="--clean-only" ( set "DO_CLEAN=1"     & set "CLEAN_ONLY=1" & set "BASH_ARGS=!BASH_ARGS! --clean-only" & shift & goto :parse_args )
if /I "%~1"=="--no-qt"      ( set "BUILD_QT=0"     & set "BASH_ARGS=!BASH_ARGS! --no-qt"      & shift & goto :parse_args )
if /I "%~1"=="--no-arm"     ( set "BUILD_ARM=0"    & set "BASH_ARGS=!BASH_ARGS! --no-arm"     & shift & goto :parse_args )
if /I "%~1"=="--no-test"    ( set "RUN_TESTS=0"    & set "BASH_ARGS=!BASH_ARGS! --no-test"    & shift & goto :parse_args )
if /I "%~1"=="--cmake"      ( set "BUILD_CMAKE=1"  & set "BASH_ARGS=!BASH_ARGS! --cmake"      & shift & goto :parse_args )
if /I "%~1"=="--keep-going" ( set "KEEP_GOING=1"   & set "BASH_ARGS=!BASH_ARGS! --keep-going" & shift & goto :parse_args )
if /I "%~1"=="--native"     ( set "FORCE_NATIVE=1" & shift & goto :parse_args )
if /I "%~1"=="-j"           goto :parse_jobs
if /I "%~1"=="--jobs"       goto :parse_jobs
if /I "%~1"=="-h"           goto :show_help
if /I "%~1"=="--help"       goto :show_help
if /I "%~1"=="/?"           goto :show_help
echo ERROR: Unknown option "%~1"
echo Run "compile.bat --help" for usage.
exit /b 2

:parse_jobs
if "%~2"=="" (
    echo ERROR: %~1 requires a positive integer argument.
    exit /b 2
)
set /a "_JCHECK=%~2" 2>nul
if not "!_JCHECK!"=="%~2" (
    echo ERROR: Invalid job count "%~2".
    exit /b 2
)
if !_JCHECK! LSS 1 (
    echo ERROR: Job count must be at least 1.
    exit /b 2
)
set "JOBS=%~2"
set "BASH_ARGS=!BASH_ARGS! -j %~2"
shift
shift
goto :parse_args

:show_help
echo OmniPy RT Gen3 [omnipy_rt_gen3] - Windows Build Script
echo.
echo Usage:
echo   compile.bat [OPTIONS]
echo.
echo Options:
echo   [no options]   Compile every component in the repository.
echo   clean, --clean Clean all build artifacts first, then compile everything.
echo   --clean-only   Remove all build artifacts across the repository and exit.
echo   --no-qt        Skip the 6 Qt6 / Qt5 desktop GUI applications.
echo   --no-arm       Skip the 4 STM32F429 bare-metal and FreeRTOS firmware samples.
echo   --no-test      Compile user_transparent_lib tests without executing them.
echo   --cmake        Also run CMake builds [into cmake-build-release].
echo   -j, --jobs N   Number of parallel build jobs [default: CPU count].
echo   --keep-going   Continue compiling remaining targets even if one fails.
echo   --native       Force native Windows CMake + ARM GCC mode [skip MSYS2].
echo   -h, --help     Show this help message.
echo.
echo Prerequisites:
echo   See BUILDING.md or run: tools\install_tools.bat --check
exit /b 0

:args_done
REM ----------------------------------------------------------------------------
REM Discover Arm GNU Toolchain and CMake paths automatically
REM ----------------------------------------------------------------------------
call :discover_arm_bin
if defined ARM_BIN set "PATH=%ARM_BIN%;%PATH%"
if exist "C:\Program Files\CMake\bin" set "PATH=%PATH%;C:\Program Files\CMake\bin"

REM ----------------------------------------------------------------------------
REM Mode 1: Full Build via MSYS2 UCRT64 (if installed and --native not set)
REM ----------------------------------------------------------------------------
if "%FORCE_NATIVE%"=="0" (
    if not defined MSYS2_ROOT (
        if exist "C:\msys64\usr\bin\bash.exe" (
            set "MSYS2_ROOT=C:\msys64"
        ) else if exist "C:\msys2\usr\bin\bash.exe" (
            set "MSYS2_ROOT=C:\msys2"
        )
    )

    if defined MSYS2_ROOT (
        set "MSYS_BASH=!MSYS2_ROOT!\usr\bin\bash.exe"
        set "MSYS_MAKE=!MSYS2_ROOT!\usr\bin\make.exe"
        set "MSYS_GCC=!MSYS2_ROOT!\ucrt64\bin\gcc.exe"
        if exist "!MSYS_BASH!" if exist "!MSYS_MAKE!" if exist "!MSYS_GCC!" (
            echo ========================================================================
            echo   OmniPy RT Gen3 [omnipy_rt_gen3] - Windows Full Build [MSYS2 UCRT64]
            echo   Repository : %REPO_ROOT%
            echo   MSYS2 Root : !MSYS2_ROOT!
            echo ========================================================================
            set "MSYSTEM=UCRT64"
            set "MSYS2_PATH_TYPE=inherit"
            set "CHERE_INVOKING=1"
            set "SHELLOPTS=igncr"
            pushd "%REPO_ROOT%"
            "!MSYS_BASH!" -lc "./compile.sh!BASH_ARGS!"
            set "BUILD_RC=!ERRORLEVEL!"
            popd
            exit /b !BUILD_RC!
        )
    )
)

REM ----------------------------------------------------------------------------
REM Mode 2: Native Windows Build (CMake + Arm GNU Toolchain, no MSYS2 needed)
REM ----------------------------------------------------------------------------
echo ========================================================================
echo   OmniPy RT Gen3 [omnipy_rt_gen3] - Native Windows Build Mode
echo   Repository : %REPO_ROOT%
echo   Jobs       : %JOBS%
echo   Note       : MSYS2 UCRT64 not active; building CMake + ARM targets.
echo                Install MSYS2 via tools\install_tools.bat to also build
echo                all GNU Make CLI apps automatically.
echo ========================================================================

set "PASS_COUNT=0"
set "FAIL_COUNT=0"
set "SKIP_COUNT=0"

if "%DO_CLEAN%"=="1" (
    call :native_clean_all
    if "%CLEAN_ONLY%"=="1" exit /b 0
)

REM 1. Native CMake builds (user_transparent_lib, stm32 CLI, 6 Qt GUIs)
where cmake >nul 2>&1
if errorlevel 1 (
    echo [WARN] cmake not found in PATH. Skipping CMake host/GUI targets.
    echo        Install via tools\install_tools.bat or see BUILDING.md.
    set /a SKIP_COUNT+=1
) else (
    call :native_cmake_build "Host C11 SDK [user_transparent_lib]" "user_transparent_lib"
    if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary

    call :native_cmake_build "Standalone STM32 Programmer CLI [jtag_programmer/stm32/cli]" "user_transparent_app\jtag_programmer\stm32\cli"
    if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary

    if "%BUILD_QT%"=="1" (
        call :native_cmake_build "Qt Desktop GUI [omni_jtag_programmer_gui]" "user_transparent_app\jtag\omni_jtag_programmer_gui"
        if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary

        call :native_cmake_build "Qt Desktop GUI [stm32_programmer_gui]" "user_transparent_app\jtag_programmer\stm32\gui"
        if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary

        call :native_cmake_build "Qt Desktop GUI [flir_thermal_gui]" "user_transparent_app\flir_lepton\gui"
        if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary

        call :native_cmake_build "Qt Desktop GUI [serial_terminal_gui]" "user_transparent_app\serial_terminal_gui"
        if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary

        call :native_cmake_build "Qt Desktop GUI [signal_generator_gui]" "user_transparent_app\signal_generator_gui"
        if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary

        call :native_cmake_build "Qt Desktop GUI [board_demo_gui]" "user_transparent_app\board_demo_gui"
        if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary
    ) else (
        echo [SKIP] 6 Qt Desktop GUIs [--no-qt]
        set /a SKIP_COUNT+=1
    )
)

REM 2. Native STM32F429 Firmware builds (using arm-none-eabi-gcc.exe directly)
if "%BUILD_ARM%"=="1" (
    if not defined ARM_BIN (
        echo.
        echo [ERROR] arm-none-eabi-gcc.exe not found.
        echo         Run virtual_board\setup_tools.bat [zero-admin] or tools\install_tools.bat,
        echo         or pass --no-arm to skip STM32F429 firmware samples.
        set /a FAIL_COUNT+=1
        if "%KEEP_GOING%"=="0" goto :native_summary
    ) else (
        call :native_build_baremetal "virtual_board\led_blink"
        if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary

        call :native_build_baremetal "virtual_board\led_relay_buzzer"
        if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary

        call :native_build_freertos
        if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary

        call :native_build_cli_jtag_example
        if errorlevel 1 if "%KEEP_GOING%"=="0" goto :native_summary
    )
) else (
    echo [SKIP] 4 STM32F429 Firmware Samples [--no-arm]
    set /a SKIP_COUNT+=1
)

:native_summary
echo.
echo ========================================================================
echo   OmniPy RT Gen3 - Native Windows Build Summary
echo ------------------------------------------------------------------------
echo   Passed: %PASS_COUNT%   Skipped: %SKIP_COUNT%   Failed: %FAIL_COUNT%
echo.
echo   Note: GNU-Make-only CLI apps [17 user_transparent_app C apps,
echo   omni_sjtag_openocd, virtual_board\tools, virtual_board\cli_jtag]
echo   require MSYS2 UCRT64. Run tools\install_tools.bat and re-run
echo   compile.bat to compile every target in the repository.
echo ========================================================================
if not "%FAIL_COUNT%"=="0" exit /b 1
exit /b 0

REM ============================================================================
REM Subroutines
REM ============================================================================

:discover_arm_bin
set "ARM_BIN="
if exist "%REPO_ROOT%\virtual_board\toolchain\arm-gnu-toolchain\bin\arm-none-eabi-gcc.exe" (
    set "ARM_BIN=%REPO_ROOT%\virtual_board\toolchain\arm-gnu-toolchain\bin"
    exit /b 0
)
where arm-none-eabi-gcc.exe >nul 2>&1
if not errorlevel 1 (
    for /f "delims=" %%P in ('where arm-none-eabi-gcc.exe') do (
        set "ARM_BIN=%%~dpP"
        if "!ARM_BIN:~-1!"=="\" set "ARM_BIN=!ARM_BIN:~0,-1!"
        exit /b 0
    )
)
for /D %%D in ("C:\Program Files (x86)\Arm GNU Toolchain*") do (
    if exist "%%~fD\bin\arm-none-eabi-gcc.exe" set "ARM_BIN=%%~fD\bin"
    for /D %%V in ("%%~fD\*") do (
        if exist "%%~fV\bin\arm-none-eabi-gcc.exe" set "ARM_BIN=%%~fV\bin"
    )
)
if defined ARM_BIN exit /b 0
for /D %%D in ("C:\Program Files\Arm GNU Toolchain*") do (
    if exist "%%~fD\bin\arm-none-eabi-gcc.exe" set "ARM_BIN=%%~fD\bin"
    for /D %%V in ("%%~fD\*") do (
        if exist "%%~fV\bin\arm-none-eabi-gcc.exe" set "ARM_BIN=%%~fV\bin"
    )
)
exit /b 0

:native_clean_all
echo.
echo === Cleaning build artifacts ===
for %%D in (
    "user_transparent_lib\cmake-build-release"
    "user_transparent_lib\lib\.obj"
    "user_transparent_app\flir_lepton\bin"
    "user_transparent_app\flir_lepton\simple_sample\bin"
    "user_transparent_app\mlx90640\bin"
    "user_transparent_app\mlx90640\simple_sample\bin"
    "user_transparent_app\jtag\stm32f4_arm\bin"
    "user_transparent_app\jtag\nrf52_arm\bin"
    "user_transparent_app\jtag\riscv_jtag\bin"
    "user_transparent_app\jtag\generic_jtag_scan\bin"
    "user_transparent_app\peripherals\adc\bin"
    "user_transparent_app\peripherals\dac\bin"
    "user_transparent_app\peripherals\led\bin"
    "user_transparent_app\peripherals\gpio\bin"
    "user_transparent_app\peripherals\i2c\bin"
    "user_transparent_app\peripherals\spi\bin"
    "user_transparent_app\peripherals\uart\bin"
    "user_transparent_app\peripherals\rs485\bin"
    "user_transparent_app\peripherals\rs232\bin"
    "user_transparent_app\jtag_programmer\stm32\cli\cmake-build-release"
    "user_transparent_app\jtag_programmer\stm32\cli\bin"
    "user_transparent_app\jtag_programmer\stm32\cli\lib\.obj"
    "user_transparent_app\jtag\omni_jtag_programmer_gui\cmake-build-release"
    "user_transparent_app\jtag\omni_jtag_programmer_gui\build"
    "user_transparent_app\jtag\omni_jtag_programmer_gui\bin"
    "user_transparent_app\jtag\omni_jtag_programmer_gui\lib\.obj"
    "user_transparent_app\jtag_programmer\stm32\gui\cmake-build-release"
    "user_transparent_app\jtag_programmer\stm32\gui\build"
    "user_transparent_app\jtag_programmer\stm32\gui\bin"
    "user_transparent_app\jtag_programmer\stm32\gui\lib\.obj"
    "user_transparent_app\flir_lepton\gui\cmake-build-release"
    "user_transparent_app\flir_lepton\gui\build"
    "user_transparent_app\flir_lepton\gui\bin"
    "user_transparent_app\flir_lepton\gui\lib\.obj"
    "user_transparent_app\serial_terminal_gui\cmake-build-release"
    "user_transparent_app\serial_terminal_gui\build"
    "user_transparent_app\serial_terminal_gui\bin"
    "user_transparent_app\serial_terminal_gui\lib\.obj"
    "user_transparent_app\signal_generator_gui\cmake-build-release"
    "user_transparent_app\signal_generator_gui\build"
    "user_transparent_app\signal_generator_gui\bin"
    "user_transparent_app\signal_generator_gui\lib\.obj"
    "user_transparent_app\board_demo_gui\cmake-build-release"
    "user_transparent_app\board_demo_gui\build"
    "user_transparent_app\board_demo_gui\bin"
    "user_transparent_app\board_demo_gui\lib\.obj"
    "virtual_board\tools\bin"
    "virtual_board\cli_jtag\bin"
    "virtual_board\led_blink\bin"
    "virtual_board\led_relay_buzzer\bin"
    "virtual_board\freertos_led_relay_buzzer\bin"
) do (
    if exist "%REPO_ROOT%\%%~D" rmdir /S /Q "%REPO_ROOT%\%%~D"
)
for %%L in (
    "user_transparent_lib\lib"
    "user_transparent_app\jtag\omni_jtag_programmer_gui\lib"
    "user_transparent_app\jtag_programmer\stm32\cli\lib"
    "user_transparent_app\jtag_programmer\stm32\gui\lib"
    "user_transparent_app\flir_lepton\gui\lib"
    "user_transparent_app\serial_terminal_gui\lib"
    "user_transparent_app\signal_generator_gui\lib"
    "user_transparent_app\board_demo_gui\lib"
) do (
    del /F /Q "%REPO_ROOT%\%%~L\*.a" 2>nul
    del /F /Q "%REPO_ROOT%\%%~L\*.dll" 2>nul
    del /F /Q "%REPO_ROOT%\%%~L\*.so" 2>nul
)
del /F /Q "%REPO_ROOT%\user_transparent_lib\lib\test\run_tests.exe" 2>nul
del /F /Q "%REPO_ROOT%\user_transparent_app\jtag\omni_sjtag_openocd\omni_sjtag_bridge.exe" 2>nul
del /F /Q "%REPO_ROOT%\virtual_board\cli_jtag\example\led_blink\blink.elf" 2>nul
del /F /Q "%REPO_ROOT%\virtual_board\cli_jtag\example\led_blink\blink.bin" 2>nul
echo Clean complete.
exit /b 0

:native_cmake_build
set "STEP_LABEL=%~1"
set "REL_DIR=%~2"
set "SRC_DIR=%REPO_ROOT%\%REL_DIR%"
set "BLD_DIR=%SRC_DIR%\cmake-build-release"
echo.
echo ------------------------------------------------------------------------
echo ^>^>^> %STEP_LABEL%
echo ------------------------------------------------------------------------
cmake -S "%SRC_DIR%" -B "%BLD_DIR%" -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 (
    echo [ERROR] CMake configure failed: %STEP_LABEL%
    set /a FAIL_COUNT+=1
    exit /b 1
)
cmake --build "%BLD_DIR%" --config Release --parallel %JOBS%
if errorlevel 1 (
    echo [ERROR] CMake build failed: %STEP_LABEL%
    set /a FAIL_COUNT+=1
    exit /b 1
)
set /a PASS_COUNT+=1
exit /b 0

:native_build_baremetal
set "REL_DIR=%~1"
set "PROJ_DIR=%REPO_ROOT%\%REL_DIR%"
echo.
echo ------------------------------------------------------------------------
echo ^>^>^> STM32F429 Bare-Metal Firmware [%REL_DIR%]
echo ------------------------------------------------------------------------
pushd "%PROJ_DIR%"
if not exist bin mkdir bin
set "CC=%ARM_BIN%\arm-none-eabi-gcc.exe"
set "OBJCOPY=%ARM_BIN%\arm-none-eabi-objcopy.exe"
set "OBJDUMP=%ARM_BIN%\arm-none-eabi-objdump.exe"
set "SIZE=%ARM_BIN%\arm-none-eabi-size.exe"
set "NM=%ARM_BIN%\arm-none-eabi-nm.exe"
set "MCU_FLAGS=-mcpu=cortex-m4 -mthumb"
set "CFLAGS=%MCU_FLAGS% -O1 -g3 -std=gnu11 -DSTM32F429xx -ffreestanding -fno-builtin -ffunction-sections -fdata-sections -Wall -Wextra"
set "LDFLAGS=%MCU_FLAGS% -nostdlib -Wl,--gc-sections -Wl,--build-id=none"

set "OBJS="
for %%F in (bsp\startup_stm32f429.c bsp\board_bsp.c src\main.c) do (
    echo   CC %%F
    "!CC!" %CFLAGS% -I. -Ibsp -Isrc -c "%%F" -o "bin\%%~nF.o"
    if errorlevel 1 (
        popd
        echo [ERROR] Failed compiling %%F in %REL_DIR%
        set /a FAIL_COUNT+=1
        exit /b 1
    )
    set "OBJS=!OBJS! bin\%%~nF.o"
)
echo   LD bin\user_app.elf
"!CC!" !OBJS! %LDFLAGS% -Wl,-Map=bin\user_app.map -T linker\stm32f429_flash.ld -o bin\user_app.elf
if errorlevel 1 (
    popd
    set /a FAIL_COUNT+=1
    exit /b 1
)
"!OBJCOPY!" -O ihex bin\user_app.elf bin\user_app.hex
"!OBJCOPY!" -O binary -R .comment bin\user_app.elf bin\user_app.bin
"!OBJDUMP!" -h -S -z bin\user_app.elf > bin\user_app.lss
"!NM!" -n bin\user_app.elf > bin\user_app.sym
"!SIZE!" bin\user_app.elf
popd
set /a PASS_COUNT+=1
exit /b 0

:native_build_freertos
echo.
echo ------------------------------------------------------------------------
echo ^>^>^> STM32F429 FreeRTOS Firmware [virtual_board\freertos_led_relay_buzzer]
echo ------------------------------------------------------------------------
call "%REPO_ROOT%\virtual_board\freertos_led_relay_buzzer\compile.bat"
if errorlevel 1 (
    set /a FAIL_COUNT+=1
    exit /b 1
)
set /a PASS_COUNT+=1
exit /b 0

:native_build_cli_jtag_example
set "PROJ_DIR=%REPO_ROOT%\virtual_board\cli_jtag\example\led_blink"
echo.
echo ------------------------------------------------------------------------
echo ^>^>^> STM32F429 Bare-Metal Firmware [virtual_board\cli_jtag\example\led_blink]
echo ------------------------------------------------------------------------
pushd "%PROJ_DIR%"
"%ARM_BIN%\arm-none-eabi-gcc.exe" -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -O2 -Wall -g -nostartfiles -Wl,--build-id=none -Tstm32f429.ld startup_stm32f429.c main.c -o blink.elf
if errorlevel 1 (
    popd
    set /a FAIL_COUNT+=1
    exit /b 1
)
"%ARM_BIN%\arm-none-eabi-size.exe" blink.elf
"%ARM_BIN%\arm-none-eabi-objcopy.exe" -O binary blink.elf blink.bin
popd
set /a PASS_COUNT+=1
exit /b 0
