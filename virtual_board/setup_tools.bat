@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ============================================================================
REM setup_tools.bat - Portable Windows Arm GNU Toolchain Setup (Zero Admin)
REM ============================================================================
REM Windows twin of virtual_board/setup_tools.sh.
REM Downloads the official open-source Arm GNU Toolchain (arm-none-eabi-gcc)
REM locally into virtual_board\toolchain\arm-gnu-toolchain\ with NO administrator
REM privileges required, and verifies Python 3 for Remote JTAG flashing to the
REM Omnipy RT Android Emulator (Pos 2: REMOTE JTAG, TCP :15554).
REM
REM Usage:
REM   setup_tools.bat           Download local ARM GCC (if missing) & check tools
REM   setup_tools.bat --check   Check tool status without downloading
REM   setup_tools.bat --force   Force re-download of Arm GNU Toolchain
REM   setup_tools.bat --help    Show usage
REM ============================================================================

set "SDK_ROOT=%~dp0"
if "%SDK_ROOT:~-1%"=="\" set "SDK_ROOT=%SDK_ROOT:~0,-1%"

if not defined ARM_GNU_VER set "ARM_GNU_VER=14.2.rel1"
set "TC_BASE=%SDK_ROOT%\toolchain"
set "TC_DIR=%TC_BASE%\arm-gnu-toolchain"
set "TC_BIN=%TC_DIR%\bin"

set "FORCE=0"
set "CHECK_ONLY=0"

:parse_args
if "%~1"=="" goto :args_done
if /I "%~1"=="--force" ( set "FORCE=1" & shift & goto :parse_args )
if /I "%~1"=="-f"      ( set "FORCE=1" & shift & goto :parse_args )
if /I "%~1"=="--check" ( set "CHECK_ONLY=1" & shift & goto :parse_args )
if /I "%~1"=="-c"      ( set "CHECK_ONLY=1" & shift & goto :parse_args )
if /I "%~1"=="--help"  goto :show_help
if /I "%~1"=="-h"      goto :show_help
if /I "%~1"=="/?"      goto :show_help
echo ERROR: Unknown option "%~1"
exit /b 2

:show_help
echo Usage: setup_tools.bat [--check ^| --force]
echo   (no args) : Download open-source Arm GNU Toolchain into .\toolchain\
echo               and verify Python 3 for Remote JTAG programming.
echo   --check   : Show current tool status without downloading.
echo   --force   : Force re-download of the local Arm GNU Toolchain.
exit /b 0

:args_done
echo ========================================================================
echo   OmniPy STM32F429 Virtual Board SDK - Windows Toolchain Setup
echo   SDK Directory : %SDK_ROOT%
echo ========================================================================

if "%FORCE%"=="1" if "%CHECK_ONLY%"=="0" (
    echo [1/2] --force specified: removing existing local toolchain...
    if exist "%TC_DIR%" rmdir /S /Q "%TC_DIR%"
)

if exist "%TC_BIN%\arm-none-eabi-gcc.exe" (
    echo [1/2] Local Arm GNU Toolchain already installed: %TC_BIN%\arm-none-eabi-gcc.exe
    goto :check_summary
)

where arm-none-eabi-gcc.exe >nul 2>&1
if not errorlevel 1 if "%FORCE%"=="0" (
    echo [1/2] System Arm GNU Toolchain already found in PATH.
    goto :check_summary
)

if "%CHECK_ONLY%"=="1" (
    echo [1/2] Arm GNU Toolchain NOT installed yet. Run: setup_tools.bat
    goto :check_summary
)

set "ARCHIVE=arm-gnu-toolchain-%ARM_GNU_VER%-mingw-w64-i686-arm-none-eabi.zip"
set "URL=https://developer.arm.com/-/media/Files/downloads/gnu/%ARM_GNU_VER%/binrel/%ARCHIVE%"
set "DL_DIR=%TC_BASE%\.downloads"
set "STAGE_DIR=%TC_BASE%\.staging"
set "ZIP_PATH=%DL_DIR%\%ARCHIVE%"

if not exist "%DL_DIR%" mkdir "%DL_DIR%"

echo [1/2] Downloading Open-Source Arm GNU Toolchain %ARM_GNU_VER% for Windows...
echo       URL  : %URL%
echo       Dest : %TC_DIR%

powershell -NoProfile -ExecutionPolicy Bypass -Command "[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -Uri $env:URL -OutFile $env:ZIP_PATH -UseBasicParsing"
if errorlevel 1 (
    echo [ERROR] Download failed. Check internet connection or run ..\tools\install_tools.bat
    exit /b 1
)

echo       Extracting %ARCHIVE% (this may take 30-90 seconds^)...
if exist "%STAGE_DIR%" rmdir /S /Q "%STAGE_DIR%"
mkdir "%STAGE_DIR%"

powershell -NoProfile -ExecutionPolicy Bypass -Command "Expand-Archive -Path $env:ZIP_PATH -DestinationPath $env:STAGE_DIR -Force"
if errorlevel 1 (
    echo [ERROR] Failed to extract %ZIP_PATH%
    rmdir /S /Q "%STAGE_DIR%" >nul 2>&1
    exit /b 1
)

set "EXTRACTED="
for /D %%D in ("%STAGE_DIR%\*") do (
    if exist "%%~fD\bin\arm-none-eabi-gcc.exe" set "EXTRACTED=%%~fD"
)

if not defined EXTRACTED (
    echo [ERROR] Extracted archive did not contain bin\arm-none-eabi-gcc.exe
    rmdir /S /Q "%STAGE_DIR%" >nul 2>&1
    exit /b 1
)

if exist "%TC_DIR%" rmdir /S /Q "%TC_DIR%"
move "%EXTRACTED%" "%TC_DIR%" >nul
rmdir /S /Q "%STAGE_DIR%" >nul 2>&1
if not "%KEEP_TARBALL%"=="1" (
    del /F /Q "%ZIP_PATH%" >nul 2>&1
    rmdir "%DL_DIR%" >nul 2>&1
)
echo       Installed: %TC_BIN%\arm-none-eabi-gcc.exe

:check_summary
echo.
echo [2/2] Environment Summary:
if exist "%TC_BIN%\arm-none-eabi-gcc.exe" (
    set "PATH=%TC_BIN%;%PATH%"
)

where arm-none-eabi-gcc.exe >nul 2>&1
if not errorlevel 1 (
    for /f "delims=" %%P in ('where arm-none-eabi-gcc.exe') do (
        echo       ARM GCC : %%P
        goto :arm_done
    )
) else (
    echo       ARM GCC : NOT FOUND
)
:arm_done

set "PY_CMD="
where python.exe >nul 2>&1 && set "PY_CMD=python"
if not defined PY_CMD (
    where py.exe >nul 2>&1 && set "PY_CMD=py -3"
)
if defined PY_CMD (
    echo       Python  : !PY_CMD! [ready for tools\stm32_remote_jtag.py]
) else (
    echo       Python  : NOT FOUND [install Python 3 via ..\tools\install_tools.bat]
)

echo ========================================================================
echo Ready! Build and flash FreeRTOS to the Omnipy RT Android Emulator:
echo   1. On Android Omnipy RT -^> Emu Mode -^> Board tab:
echo      Flip BOARD SWITCH to Pos 2 [REMOTE JTAG] and note the Wi-Fi IP.
echo   2. Run:
echo      cd "%SDK_ROOT%\freertos_led_relay_buzzer"
echo      compile.bat
echo      run.bat ^<android-emulator-ip^>
echo ========================================================================
exit /b 0
