@echo off
setlocal enabledelayedexpansion
echo ============================================
echo   WorkPay Tracker v2 -- Build Script
echo ============================================
echo.

REM ── Download WebView2 SDK via nuget ───────────────────────
if not exist "nuget.exe" (
    echo Downloading NuGet...
    powershell -Command "Invoke-WebRequest -Uri 'https://dist.nuget.org/win-x86-commandline/latest/nuget.exe' -OutFile 'nuget.exe'"
)
if not exist "packages\Microsoft.Web.WebView2" (
    echo Downloading WebView2 SDK...
    nuget.exe install Microsoft.Web.WebView2 -OutputDirectory packages -NonInteractive
    if %errorlevel% neq 0 (
        echo NuGet failed. Trying manual download...
        goto MANUAL_SDK
    )
)
goto FOUND_SDK

:MANUAL_SDK
echo.
echo Could not auto-download WebView2 SDK.
echo Please download manually:
echo   https://www.nuget.org/packages/Microsoft.Web.WebView2
echo Extract and place WebView2.h in this folder.
pause
exit /b 1

:FOUND_SDK
REM Find the WebView2 package folder
for /d %%D in (packages\Microsoft.Web.WebView2.*) do set WV2_DIR=%%D
echo WebView2 SDK: !WV2_DIR!

REM Set include and lib paths
set INCLUDE_PATH=!WV2_DIR!\build\native\include
set LIB_PATH=!WV2_DIR!\build\native\x64

REM ── Check for MSVC (Visual Studio) ────────────────────────
set VCVARS_PATH=
for %%P in (
    "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
    "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat"
    "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
    "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
    "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat"
    "C:\Program Files (x86)\Microsoft Visual Studio\2019\Professional\VC\Auxiliary\Build\vcvars64.bat"
    "C:\Program Files (x86)\Microsoft Visual Studio\2019\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
    "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
) do (
    if exist %%P (
        set "VCVARS_PATH=%%~P"
        goto BUILD_MSVC
    )
)

REM ── Fallback to g++ ───────────────────────────────────────
where g++ >nul 2>&1
if %errorlevel% neq 0 (
    echo ERROR: Neither MSVC nor g++ was found.
    echo Install Visual Studio 2022 or MinGW from https://winlibs.com
    pause & exit /b 1
)

echo Compiler: & g++ --version & echo.
echo Compiling resources with windres...
windres resource.rc -O coff -o resource.res
echo Compiling WorkPayTracker.exe with g++...
g++ -std=c++14 ^
    -o WorkPayTracker.exe ^
    main.cpp ^
    resource.res ^
    -I"!INCLUDE_PATH!" ^
    -L"!LIB_PATH!" ^
    -mwindows ^
    -lWebView2LoaderStatic ^
    -lole32 -lshell32 -lshlwapi -lversion ^
    -static-libgcc -static-libstdc++ ^
    -O2
goto BUILD_CHECK

:BUILD_MSVC
echo Found MSVC environment: !VCVARS_PATH!
echo Initializing MSVC x64 build environment...
call "!VCVARS_PATH!" >nul
echo Compiling resources with rc.exe...
rc.exe resource.rc
echo Compiling WorkPayTracker.exe with MSVC (cl.exe)...
cl.exe /std:c++17 /EHsc /O2 main.cpp resource.res ^
    /I"!INCLUDE_PATH!" ^
    /FeWorkPayTracker.exe ^
    /link /LIBPATH:"!LIB_PATH!" ^
    WebView2LoaderStatic.lib shlwapi.lib user32.lib shell32.lib ole32.lib version.lib gdi32.lib advapi32.lib
goto BUILD_CHECK

:BUILD_CHECK
if %errorlevel% equ 0 (
    echo.
    echo ============================================
    echo   BUILD SUCCESSFUL -- WorkPayTracker.exe
    echo ============================================
    echo.
    echo Launching...
    start WorkPayTracker.exe
) else (
    echo.
    echo BUILD FAILED. Errors above.
    echo.
    echo Common fix: WebView2 runtime not installed.
    echo Download from:
    echo   https://developer.microsoft.com/microsoft-edge/webview2/
    pause
)
