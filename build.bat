@echo off
setlocal EnableDelayedExpansion

:select_project
echo.
echo Select project to build:
echo   [1 or B] busmon
echo   [2 or V] VGA-2040 (Waveshare RP2040 Zero)
echo   [3 or A] ACIA (6551 USB)
echo   [4 or P] VGA-2350 (Olimex PICO2-XXL)
echo   [5 or G] VGA-2350 (Pimoroni PGA2350)
set "PROJECT_CHOICE="
set /p "PROJECT_CHOICE=Choice (then press Enter): "
if not defined PROJECT_CHOICE (
    echo No choice entered.
    exit /b 1
)
if /i "!PROJECT_CHOICE!"=="1" goto :select_busmon
if /i "!PROJECT_CHOICE!"=="B" goto :select_busmon
if /i "!PROJECT_CHOICE!"=="2" goto :select_vga
if /i "!PROJECT_CHOICE!"=="V" goto :select_vga
if /i "!PROJECT_CHOICE!"=="3" goto :select_acia
if /i "!PROJECT_CHOICE!"=="A" goto :select_acia
if /i "!PROJECT_CHOICE!"=="4" goto :select_vga_2350
if /i "!PROJECT_CHOICE!"=="P" goto :select_vga_2350
if /i "!PROJECT_CHOICE!"=="5" goto :select_pga2350
if /i "!PROJECT_CHOICE!"=="G" goto :select_pga2350
echo Invalid choice. Enter 1-5, B, V, A, P or G.
goto :select_project

:select_busmon
set "PROJECT_NAME=busmon"
set "PICO_BOARD=olimex_rp2350_xxl"
goto :project_selected

:select_vga
set "PROJECT_NAME=VGA-2040"
set "PICO_BOARD=waveshare_rp2040_zero"
goto :project_selected

:select_acia
set "PROJECT_NAME=ACIA"
set "PICO_BOARD=waveshare_rp2040_zero"
goto :project_selected

:select_vga_2350
set "PROJECT_NAME=VGA-2350"
set "PICO_BOARD=olimex_rp2350_xxl"
goto :project_selected

:select_pga2350
set "PROJECT_NAME=VGA-2350"
set "PICO_BOARD=pimoroni_pga2350"

:project_selected
set "PICO_SDK_PATH=C:\pico-sdk-2.3.1"
set "PICO_TOOLCHAIN_PATH=C:\arm-none-eabi\bin"
set "PROJECT_DIR=%~dp0%PROJECT_NAME%"
set "BUILD_DIR=%~dp0build-%PROJECT_NAME%-%PICO_BOARD%"

if not exist "%PROJECT_DIR%\CMakeLists.txt" (
    echo ERROR: CMakeLists.txt was not found in "%PROJECT_DIR%".
    pause
    exit /b 1
)

if not exist "%PICO_SDK_PATH%\external\pico_sdk_import.cmake" (
    echo ERROR: Pico SDK was not found at "%PICO_SDK_PATH%".
    pause
    exit /b 1
)

where cmake >nul 2>nul
if errorlevel 1 (
    echo ERROR: CMake was not found in PATH.
    pause
    exit /b 1
)

where ninja >nul 2>nul
if errorlevel 1 (
    echo ERROR: Ninja was not found in PATH.
    pause
    exit /b 1
)

if not exist "%PICO_TOOLCHAIN_PATH%\arm-none-eabi-gcc.exe" (
    echo ERROR: ARM GCC was not found in "%PICO_TOOLCHAIN_PATH%".
    pause
    exit /b 1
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

echo Configuring %PROJECT_NAME% for %PICO_BOARD%...
cmake -S "%PROJECT_DIR%" -B "%BUILD_DIR%" -G Ninja "-DPICO_SDK_PATH=%PICO_SDK_PATH%" "-DPICO_TOOLCHAIN_PATH=%PICO_TOOLCHAIN_PATH%" -DPICO_BOARD=%PICO_BOARD%
if errorlevel 1 goto :failed

echo Building %PROJECT_NAME%...
cmake --build "%BUILD_DIR%"
if errorlevel 1 goto :failed

echo.
echo Build completed. UF2 output is in "%BUILD_DIR%".
pause
exit /b 0

:missing_vs
echo ERROR: Visual Studio C++ Build Tools were not found or could not be initialized.
echo Install the C++ build tools or run this script from a Visual Studio Developer Command Prompt.
pause
exit /b 1

:failed
echo.
echo Build failed. Check the error messages above.
pause
exit /b 1
