@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ============================================================================
REM program.bat - Compile & Flash FreeRTOS Firmware to Omnipy RT Emulator (:15554)
REM ============================================================================
REM Usage:
REM   program.bat                       Uses IP & Port from emulator.ini
REM   program.bat 192.168.0.213         Override target IP (Android phone)
REM   program.bat 192.168.0.213 15554   Override target IP and Port
REM ============================================================================

cd /d "%~dp0"

call compile.bat
if errorlevel 1 exit /b 1

set "PY_CMD="
where python.exe >nul 2>&1 && set "PY_CMD=python"
if not defined PY_CMD ( where py.exe >nul 2>&1 && set "PY_CMD=py -3" )
if not defined PY_CMD (
    echo [ERROR] Python 3 not found. Install Python 3 via ..\..\tools\install_tools.bat
    exit /b 1
)

set "JTAG_ARGS=--ini emulator.ini"
if not "%~1"=="" set "JTAG_ARGS=%JTAG_ARGS% --host %~1"
if not "%~2"=="" set "JTAG_ARGS=%JTAG_ARGS% --port %~2"

echo.
echo === Programming FreeRTOS firmware via Remote JTAG [:15554] ===
%PY_CMD% tools\stm32_remote_jtag.py %JTAG_ARGS% flash bin\user_app.bin --addr 0x08000000 --reset
if errorlevel 1 (
    echo.
    echo [ERROR] Remote JTAG programming failed.
    echo   1. On Android Omnipy RT -^> Emu Mode -^> Board tab, flip BOARD SWITCH to Pos 2 [REMOTE JTAG].
    echo   2. Pass your emulator IP: program.bat ^<phone-or-pc-ip^>
    exit /b 1
)
exit /b 0
