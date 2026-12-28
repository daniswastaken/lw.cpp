@echo off
setlocal enabledelayedexpansion

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo ERROR: vswhere.exe not found at "%VSWHERE%"
    exit /b 1
)

for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -products * -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
    set "VSINSTALL=%%i"
)

if not defined VSINSTALL (
    echo ERROR: Visual Studio Build Tools with VC x86/x64 tools not found.
    exit /b 1
)

call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
    echo ERROR: vcvars64.bat failed.
    exit /b 1
)

set "BUILD_DIR=build"
if not "%~1"=="" set "BUILD_DIR=%~1"
shift
set "EXTRA_CMAKE_ARGS="
:loop
if "%~1"=="" goto afterloop
set "EXTRA_CMAKE_ARGS=!EXTRA_CMAKE_ARGS! "%~1""
shift
goto loop
:afterloop

cmake -S . -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release !EXTRA_CMAKE_ARGS!
if errorlevel 1 exit /b 1

cmake --build "%BUILD_DIR%"
if errorlevel 1 exit /b 1

exit /b 0
