@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ============================================================================
REM OmniPy RT Gen3 (omnipy_rt_gen3) - All-in-One Windows Tool Installer
REM ============================================================================
REM Installs all required Windows development tools for OmniPy RT Gen3:
REM   - Git, CMake, Python 3 (via winget)
REM   - MSYS2 UCRT64 toolchain: GCC, G++, GNU Make, Ninja, pkg-config
REM   - Arm GNU Toolchain (arm-none-eabi-gcc) for STM32F429 firmware samples
REM   - OpenOCD, GDB Multiarch, ST-LINK tools (via MSYS2)
REM   - Qt6 Base development kit / qmake6 (via MSYS2, for Qt JTAG Programmer GUI)
REM
REM Usage:
REM   tools\install_tools.bat              Install all tools (default)
REM   tools\install_tools.bat --build      Install all tools and build CMake SDK
REM   tools\install_tools.bat --no-qt      Skip Qt6 development packages
REM   tools\install_tools.bat --no-arm     Skip ARM GCC / OpenOCD / ST-LINK
REM   tools\install_tools.bat --check      Check tool status without installing
REM   tools\install_tools.bat --help       Show usage
REM ============================================================================

set "SCRIPT_DIR=%~dp0"
for %%I in ("%SCRIPT_DIR%..") do set "REPO_ROOT=%%~fI"

set "INSTALL_QT=1"
set "INSTALL_ARM=1"
set "RUN_BUILD=0"
set "CHECK_ONLY=0"
set "MSYS2_ROOT=C:\msys64"

:parse_args
if "%~1"=="" goto :args_done
if /I "%~1"=="--no-qt"  ( set "INSTALL_QT=0"  & shift & goto :parse_args )
if /I "%~1"=="--no-arm" ( set "INSTALL_ARM=0" & shift & goto :parse_args )
if /I "%~1"=="--build"  ( set "RUN_BUILD=1"   & shift & goto :parse_args )
if /I "%~1"=="--check"  ( set "CHECK_ONLY=1"  & shift & goto :parse_args )
if /I "%~1"=="--help"   goto :show_help
if /I "%~1"=="-h"       goto :show_help
if /I "%~1"=="/?"       goto :show_help
echo ERROR: Unknown option "%~1"
echo Run "tools\install_tools.bat --help" for usage.
exit /b 2

:show_help
echo OmniPy RT Gen3 - Windows Tool Installer
echo.
echo Usage:
echo   tools\install_tools.bat [OPTIONS]
echo.
echo Options:
echo   (no options)   Install all tools (Git, CMake, Python 3, MSYS2 GCC/Make,
echo                  ARM GCC, OpenOCD, GDB, ST-LINK, and Qt6 dev).
echo   --build        Also build user_transparent_lib (CMake) after installing.
echo   --no-qt        Skip Qt6 packages (omni_jtag_programmer_gui).
echo   --no-arm       Skip Arm GNU Toolchain, OpenOCD, GDB, and ST-LINK tools.
echo   --check        Display installed tool status without installing.
echo   --help         Show this help message.
exit /b 0

:args_done
echo ========================================================================
echo   OmniPy RT Gen3 (omnipy_rt_gen3) - Windows Tool Setup
echo   Repository : %REPO_ROOT%
echo ========================================================================

if "%CHECK_ONLY%"=="1" (
    call :refresh_session_path
    call :verify_tools
    exit /b 0
)

REM ----------------------------------------------------------------------------
REM 1. Verify winget is available
REM ----------------------------------------------------------------------------
where winget >nul 2>&1
if errorlevel 1 (
    echo [ERROR] 'winget' [Windows Package Manager] was not found.
    echo         Please install "App Installer" from the Microsoft Store, or update
    echo         Windows 10/11, then re-run: tools\install_tools.bat
    exit /b 1
)

echo.
echo [1/4] Installing core Windows packages via winget...
call :winget_install "Git"     "Git.Git"
call :winget_install "CMake"   "Kitware.CMake"
call :winget_install "Python3" "Python.Python.3.12"
call :winget_install "MSYS2"   "MSYS2.MSYS2"

if "%INSTALL_ARM%"=="1" (
    call :winget_install "Arm GNU Toolchain" "Arm.GnuArmEmbeddedToolchain"
)

REM ----------------------------------------------------------------------------
REM 2. Install GCC/G++, Make, OpenOCD, GDB, ST-LINK & Qt6 inside MSYS2 UCRT64
REM ----------------------------------------------------------------------------
echo.
echo [2/4] Installing C/C++, Make, Debuggers, and Qt6 in MSYS2 UCRT64...
set "MSYS_BASH=%MSYS2_ROOT%\usr\bin\bash.exe"
if not exist "%MSYS_BASH%" (
    echo [WARN] MSYS2 bash not found at %MSYS_BASH%.
    echo        If MSYS2 was installed to a custom path, set MSYS2_ROOT and re-run.
    goto :configure_path
)

set "MSYS_PKGS=make mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf"

if "%INSTALL_ARM%"=="1" (
    set "MSYS_PKGS=%MSYS_PKGS% mingw-w64-ucrt-x86_64-openocd mingw-w64-ucrt-x86_64-gdb-multiarch"
)

if "%INSTALL_QT%"=="1" (
    set "MSYS_PKGS=%MSYS_PKGS% mingw-w64-ucrt-x86_64-qt6-base"
)

echo   Updating MSYS2 package databases and installing toolchain packages...
"%MSYS_BASH%" -lc "pacman -Sy --needed --noconfirm %MSYS_PKGS%"
if errorlevel 1 (
    echo [WARN] Some MSYS2 packages reported a non-zero exit code.
    echo        Re-trying once after keyring/database sync...
    "%MSYS_BASH%" -lc "pacman -Syu --noconfirm || true"
    "%MSYS_BASH%" -lc "pacman -Sy --needed --noconfirm %MSYS_PKGS%"
)

if "%INSTALL_ARM%"=="1" (
    REM Optional ST-LINK tools - best effort
    "%MSYS_BASH%" -lc "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-stlink" >nul 2>&1
)

REM ----------------------------------------------------------------------------
REM 3. Add toolchain bin directories safely to User PATH (via PowerShell)
REM ----------------------------------------------------------------------------
:configure_path
echo.
echo [3/4] Updating User PATH for MSYS2 UCRT64, CMake, Git, and ARM GCC...
call :add_user_path "%MSYS2_ROOT%\ucrt64\bin"
call :add_user_path "%MSYS2_ROOT%\usr\bin"
call :add_user_path "C:\Program Files\CMake\bin"
call :add_user_path "C:\Program Files\Git\cmd"

if "%INSTALL_ARM%"=="1" (
    for /D %%D in ("C:\Program Files (x86)\Arm GNU Toolchain*") do (
        if exist "%%~fD\bin\arm-none-eabi-gcc.exe" call :add_user_path "%%~fD\bin"
        for /D %%V in ("%%~fD\*") do (
            if exist "%%~fV\bin\arm-none-eabi-gcc.exe" call :add_user_path "%%~fV\bin"
        )
    )
    for /D %%D in ("C:\Program Files\Arm GNU Toolchain*") do (
        if exist "%%~fD\bin\arm-none-eabi-gcc.exe" call :add_user_path "%%~fD\bin"
        for /D %%V in ("%%~fD\*") do (
            if exist "%%~fV\bin\arm-none-eabi-gcc.exe" call :add_user_path "%%~fV\bin"
        )
    )
)

call :refresh_session_path

REM ----------------------------------------------------------------------------
REM 4. Verify installed tools (and optionally build SDK)
REM ----------------------------------------------------------------------------
echo.
echo [4/4] Verifying installed tools...
call :verify_tools

if "%RUN_BUILD%"=="1" (
    echo.
    echo Building user_transparent_lib with CMake...
    cmake -S "%REPO_ROOT%\user_transparent_lib" -B "%REPO_ROOT%\build_lib" -G "MinGW Makefiles"
    if not errorlevel 1 (
        cmake --build "%REPO_ROOT%\build_lib"
    ) else (
        echo [WARN] CMake build failed. Open a new terminal so PATH refreshes and retry:
        echo        cmake -S user_transparent_lib -B build_lib ^&^& cmake --build build_lib
    )
)

echo.
echo ========================================================================
echo   Setup complete! Open a NEW Command Prompt / PowerShell / MSYS2 UCRT64
echo   window so the updated PATH takes effect, then run:
echo.
echo     cd /d "%REPO_ROOT%"
echo     cmake -S user_transparent_lib -B build_lib
echo     cmake --build build_lib
echo.
echo   Or inside the MSYS2 UCRT64 terminal:
echo     make test
echo     make all
if "%INSTALL_QT%"=="1" echo     make jtag-gui
if "%INSTALL_ARM%"=="1" echo     make -C virtual_board/freertos_led_relay_buzzer all
echo ========================================================================
exit /b 0

REM ============================================================================
REM Subroutines
REM ============================================================================

:winget_install
set "PKG_NAME=%~1"
set "PKG_ID=%~2"
echo   -^> Installing/checking %PKG_NAME% (%PKG_ID%)...
winget list --exact --id "%PKG_ID%" >nul 2>&1
if "!ERRORLEVEL!"=="0" (
    echo      Already installed: %PKG_NAME%
    exit /b 0
)
winget install --exact --id "%PKG_ID%" --silent --accept-package-agreements --accept-source-agreements
if errorlevel 1 (
    echo [WARN] winget returned non-zero for !PKG_NAME! [!PKG_ID!]. Continuing...
)
exit /b 0

:add_user_path
set "NEW_DIR=%~1"
if not exist "%NEW_DIR%" exit /b 0
powershell -NoProfile -ExecutionPolicy Bypass -Command "$d = $env:NEW_DIR; $cur = [Environment]::GetEnvironmentVariable('Path', 'User'); if (-not $cur) { $cur = '' }; $parts = $cur -split ';' | Where-Object { $_ -ne '' }; if ($parts -notcontains $d) { [Environment]::SetEnvironmentVariable('Path', (($parts + $d) -join ';'), 'User'); Write-Host ('  Added to User PATH: ' + $d) } else { Write-Host ('  Already in User PATH: ' + $d) }"
exit /b 0

:refresh_session_path
if exist "%MSYS2_ROOT%\ucrt64\bin" set "PATH=%MSYS2_ROOT%\ucrt64\bin;%PATH%"
if exist "%MSYS2_ROOT%\usr\bin"    set "PATH=%MSYS2_ROOT%\usr\bin;%PATH%"
if exist "C:\Program Files\CMake\bin" set "PATH=C:\Program Files\CMake\bin;%PATH%"
if exist "C:\Program Files\Git\cmd"   set "PATH=C:\Program Files\Git\cmd;%PATH%"
for /D %%D in ("C:\Program Files (x86)\Arm GNU Toolchain*") do (
    if exist "%%~fD\bin\arm-none-eabi-gcc.exe" set "PATH=%%~fD\bin;!PATH!"
    for /D %%V in ("%%~fD\*") do (
        if exist "%%~fV\bin\arm-none-eabi-gcc.exe" set "PATH=%%~fV\bin;!PATH!"
    )
)
for /D %%D in ("C:\Program Files\Arm GNU Toolchain*") do (
    if exist "%%~fD\bin\arm-none-eabi-gcc.exe" set "PATH=%%~fD\bin;!PATH!"
    for /D %%V in ("%%~fD\*") do (
        if exist "%%~fV\bin\arm-none-eabi-gcc.exe" set "PATH=%%~fV\bin;!PATH!"
    )
)
exit /b 0

:check_one
set "LABEL=%~1"
set "BIN=%~2"
where %BIN% >nul 2>&1
if not errorlevel 1 (
    for /f "delims=" %%P in ('where %BIN%') do (
        echo   [OK]      !LABEL! : %%P
        exit /b 0
    )
) else (
    echo   [MISSING] !LABEL! : !BIN! not found in PATH
)
exit /b 0

:verify_tools
echo ------------------------------------------------------------------------
call :check_one "Git             " git
call :check_one "C Compiler      " gcc
call :check_one "C++ Compiler    " g++
call :check_one "GNU Make        " make
call :check_one "CMake           " cmake
call :check_one "Python 3        " python
if "%INSTALL_ARM%"=="1" (
    call :check_one "ARM GCC         " arm-none-eabi-gcc
    call :check_one "OpenOCD         " openocd
    call :check_one "GDB Multiarch   " gdb-multiarch
)
if "%INSTALL_QT%"=="1" (
    call :check_one "Qt6 qmake6      " qmake6
)
echo ------------------------------------------------------------------------
exit /b 0
