@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ============================================================================
REM run_debug.bat - Build, Flash, Halt at Reset & Open Interactive JTAG Debugger
REM ============================================================================
REM Usage:
REM   run_debug.bat                      Uses IP & Port from emulator.ini
REM   run_debug.bat 192.168.0.213        Override target IP (Android phone)
REM   run_debug.bat 192.168.0.213 15554  Override target IP and Port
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
echo === Programming & halting at Reset_Handler ===
%PY_CMD% tools\stm32_remote_jtag.py %JTAG_ARGS% flash bin\user_app.bin --addr 0x08000000 --reset-halt
if errorlevel 1 exit /b 1

echo.
echo === Launching interactive Remote JTAG debugger ===
echo   Tips: 'run', 'halt', 'step', 'regs', 'uart send s', 'uart send r'
echo.
%PY_CMD% tools\stm32_remote_jtag.py %JTAG_ARGS% debug
exit /b %ERRORLEVEL%
