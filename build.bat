@echo off
setlocal EnableDelayedExpansion

set "INTERACTIVE="
if not "%~2"=="" goto :usage_error
if /i "%~1"=="--help" goto :help
set "PROJECT_CHOICE=%~1"
if defined PROJECT_CHOICE goto :resolve_project
set "INTERACTIVE=1"

:select_project
echo.
echo Select project to build:
echo   [1 or B] busmon
echo   [2 or V] PicoVGA (Waveshare RP2040 Zero)
echo   [3 or A] ACIA (6551 USB)
echo   [4 or P] PicoVGA (Olimex PICO2-XXL V2)
echo   [5 or G] PicoVGA (Pimoroni PGA2350)
echo   [6] All three VGA profiles
set "PROJECT_CHOICE="
set /p "PROJECT_CHOICE=Choice (then press Enter): "
if not defined PROJECT_CHOICE (
    echo No choice entered.
    exit /b 1
)

:resolve_project
set "BUILD_TARGET="
for %%A in (1 B busmon) do if /i "!PROJECT_CHOICE!"=="%%A" set "BUILD_TARGET=busmon"
for %%A in (2 V rp2040-zero) do if /i "!PROJECT_CHOICE!"=="%%A" set "BUILD_TARGET=rp2040-zero"
for %%A in (3 A acia) do if /i "!PROJECT_CHOICE!"=="%%A" set "BUILD_TARGET=acia"
for %%A in (4 P olimex-v2) do if /i "!PROJECT_CHOICE!"=="%%A" set "BUILD_TARGET=olimex-v2"
for %%A in (5 G pga2350) do if /i "!PROJECT_CHOICE!"=="%%A" set "BUILD_TARGET=pga2350"
for %%A in (6 all) do if /i "!PROJECT_CHOICE!"=="%%A" set "BUILD_TARGET=all"
if not defined BUILD_TARGET (
    if not defined INTERACTIVE goto :usage_error
    echo Invalid choice. Enter 1-6, B, V, A, P or G.
    goto :select_project
)

set "PICO_SDK_PATH=C:\pico-sdk-2.3.1"
set "PICO_TOOLCHAIN_PATH=C:\arm-none-eabi\bin"

if not exist "%PICO_SDK_PATH%\external\pico_sdk_import.cmake" (
    echo ERROR: Pico SDK was not found at "%PICO_SDK_PATH%".
    goto :failed
)

where cmake >nul 2>nul
if errorlevel 1 (
    echo ERROR: CMake was not found in PATH.
    goto :failed
)

where ninja >nul 2>nul
if errorlevel 1 (
    echo ERROR: Ninja was not found in PATH.
    goto :failed
)

if not exist "%PICO_TOOLCHAIN_PATH%\arm-none-eabi-gcc.exe" (
    echo ERROR: ARM GCC was not found in "%PICO_TOOLCHAIN_PATH%".
    goto :failed
)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :missing_vs
set "VSINSTALL="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
if not defined VSINSTALL goto :missing_vs

call "%VSINSTALL%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
if errorlevel 1 goto :missing_vs
where cl >nul 2>nul
if errorlevel 1 goto :missing_vs

call :build_%BUILD_TARGET%
if errorlevel 1 goto :failed
echo.
echo Build completed.
if defined INTERACTIVE pause
exit /b 0

:build_all
for %%T in (rp2040-zero pga2350 olimex-v2) do (
    call :build_%%T
    if errorlevel 1 exit /b 1
)
exit /b 0

:build_busmon
call :build_project busmon olimex_rp2350_xxl
exit /b %errorlevel%

:build_rp2040-zero
call :build_project VGA-2350 waveshare_rp2040_zero picovga-rp2040-zero.uf2
exit /b %errorlevel%

:build_acia
call :build_project ACIA waveshare_rp2040_zero
exit /b %errorlevel%

:build_olimex-v2
call :build_project VGA-2350 olimex_rp2350_xxl picovga-olimex-v2.uf2
exit /b %errorlevel%

:build_pga2350
call :build_project VGA-2350 pimoroni_pga2350 picovga-pga2350.uf2
exit /b %errorlevel%

:build_project
set "PROJECT_NAME=%~1"
set "PICO_BOARD=%~2"
set "UF2_NAME=%~3"
set "PROJECT_DIR=%~dp0%PROJECT_NAME%"
set "BUILD_DIR=%~dp0build-%PROJECT_NAME%-%PICO_BOARD%"

if not exist "%PROJECT_DIR%\CMakeLists.txt" (
    echo ERROR: CMakeLists.txt was not found in "%PROJECT_DIR%".
    exit /b 1
)

echo.
echo Configuring %PROJECT_NAME% for %PICO_BOARD%...
cmake -S "%PROJECT_DIR%" -B "%BUILD_DIR%" -G Ninja "-DPICO_SDK_PATH=%PICO_SDK_PATH%" "-DPICO_TOOLCHAIN_PATH=%PICO_TOOLCHAIN_PATH%" -DPICO_BOARD=%PICO_BOARD%
if errorlevel 1 exit /b 1

echo Building %PROJECT_NAME% for %PICO_BOARD%...
cmake --build "%BUILD_DIR%"
if errorlevel 1 exit /b 1

if not defined UF2_NAME (
    echo UF2 output is in "%BUILD_DIR%".
    exit /b 0
)

set "SOURCE_UF2=%BUILD_DIR%\pet_vga.uf2"
if not exist "%SOURCE_UF2%" (
    echo ERROR: Expected UF2 was not found: "%SOURCE_UF2%".
    exit /b 1
)
copy /y "%SOURCE_UF2%" "%BUILD_DIR%\%UF2_NAME%" >nul
if errorlevel 1 (
    echo ERROR: Could not copy UF2 to "%BUILD_DIR%\%UF2_NAME%".
    exit /b 1
)
echo UF2: "%BUILD_DIR%\%UF2_NAME%"
exit /b 0

:missing_vs
echo ERROR: Visual Studio C++ Build Tools were not found or could not be initialized.
echo Install the C++ build tools or run this script from a Visual Studio Developer Command Prompt.

:failed
echo.
echo Build failed. Check the error messages above.
if defined INTERACTIVE pause
exit /b 1

:usage_error
echo ERROR: Pass one supported build target.
call :print_usage
exit /b 1

:help
call :print_usage
exit /b 0

:print_usage
echo Usage: build.bat [all ^| rp2040-zero ^| pga2350 ^| olimex-v2 ^| busmon ^| acia]
echo Run without arguments for the interactive menu.
echo all builds the three VGA profiles. olimex-v2 requires the V2 carrier.
exit /b 0
