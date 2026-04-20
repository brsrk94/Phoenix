@echo off
REM ================================================================
REM  Phoenix Windows Build Script
REM  
REM  Prerequisites (install via vcpkg or manually):
REM    1. Visual Studio 2019+ with C++ Desktop workload
REM       OR MinGW-w64 (g++ 7+)
REM    2. vcpkg install boost-asio:x64-windows libsodium:x64-windows
REM
REM  Usage: build_win.bat
REM ================================================================

echo.
echo      _,="( _  )"=,_
echo    _,'    \_^>\_/    ',_
echo    .7,     {  }     ,\.
echo     '/:,  .m  m.  ,:\''
echo       ')",(/  \),"('
echo          '{'!!'}'
echo.
echo    Building Phoenix for Windows...
echo.

REM --- Try MSVC first ---
where cl >nul 2>nul
if %ERRORLEVEL% EQU 0 (
    echo [*] Using MSVC compiler
    if not defined VCPKG_ROOT (
        echo [!] VCPKG_ROOT not set. Please set it or edit this script.
        echo     Example: set VCPKG_ROOT=C:\vcpkg
        pause
        exit /b 1
    )
    
    if not exist build mkdir build
    
    cl /std:c++17 /EHsc /O2 ^
        /I"%VCPKG_ROOT%\installed\x64-windows\include" ^
        src\client\client_win.cpp src\common\crypto.cpp ^
        /Fe:build\phoenix.exe ^
        /link /LIBPATH:"%VCPKG_ROOT%\installed\x64-windows\lib" ^
        libsodium.lib ws2_32.lib
    
    if %ERRORLEVEL% EQU 0 (
        echo.
        echo   [OK] Built: build\phoenix.exe
        echo.
        echo   Copy libsodium.dll from %VCPKG_ROOT%\installed\x64-windows\bin\ 
        echo   to the same folder as phoenix.exe
    ) else (
        echo   [FAIL] Build failed
    )
    goto :done
)

REM --- Try MinGW ---
where g++ >nul 2>nul
if %ERRORLEVEL% EQU 0 (
    echo [*] Using MinGW g++ compiler
    echo [!] Make sure Boost and libsodium headers are in your include path.
    
    if not exist build mkdir build
    
    g++ -std=c++17 -Wall -O2 ^
        -DWIN32_LEAN_AND_MEAN ^
        src\client\client_win.cpp src\common\crypto.cpp ^
        -o build\phoenix.exe ^
        -lsodium -lws2_32 -lpthread
    
    if %ERRORLEVEL% EQU 0 (
        echo.
        echo   [OK] Built: build\phoenix.exe
    ) else (
        echo   [FAIL] Build failed
    )
    goto :done
)

echo [!] No C++ compiler found!
echo     Install Visual Studio with "Desktop development with C++"
echo     or install MinGW-w64.

:done
pause
