@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ============================================================================
REM run.bat - Build, Flash, Run FreeRTOS & Stream Live Debug6 UART (:15554)
REM ============================================================================
REM Usage:
REM   run.bat                             Uses IP & Port from emulator.ini
REM   run.bat 192.168.0.213               Override target IP (Android phone)
REM   run.bat 192.168.0.213 15554         Override target IP and Port
REM   run.bat 192.168.0.213 --no-uart     Flash and run without UART console
REM ============================================================================

cd /d "%~dp0"

set "FOLLOW_UART=1"
set "HOST="
set "PORT="

:parse_args
if "%~1"=="" goto :args_done
if /I "%~1"=="--no-uart" (
    set "FOLLOW_UART=0"
    shift
    goto :parse_args
)
if not defined HOST (
    set "HOST=%~1"
) else if not defined PORT (
    set "PORT=%~1"
)
shift
goto :parse_args

:args_done
call program.bat %HOST% %PORT%
if errorlevel 1 exit /b 1

if "%FOLLOW_UART%"=="0" exit /b 0

set "PY_CMD="
where python.exe >nul 2>&1 && set "PY_CMD=python"
if not defined PY_CMD ( where py.exe >nul 2>&1 && set "PY_CMD=py -3" )

set "JTAG_ARGS=--ini emulator.ini"
if defined HOST set "JTAG_ARGS=%JTAG_ARGS% --host %HOST%"
if defined PORT set "JTAG_ARGS=%JTAG_ARGS% --port %PORT%"

echo.
echo === Streaming live FreeRTOS Debug6 UART [Ctrl+C to detach; firmware keeps running] ===
%PY_CMD% tools\stm32_remote_jtag.py %JTAG_ARGS% uart
exit /b %ERRORLEVEL%
