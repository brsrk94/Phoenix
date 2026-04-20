@echo off
chcp 65001 >nul 2>nul
title Phoenix - Anonymous Encrypted Chat

echo.
echo      _,="( _  )"=,_
echo    _,'    \_^>\_/    ',_
echo    .7,     {  }     ,\.
echo     '/:,  .m  m.  ,:\'
echo       ')",(/  \),"('
echo          '{'!!'}'
echo.
echo    Phoenix - Anonymous Encrypted Chat
echo.

if "%~1"=="" goto menu
if /I "%~1"=="join" goto join
if /I "%~1"=="create" goto create
goto menu

:menu
echo   Usage (drag-and-drop this file or run from CMD):
echo.
echo     phoenix.bat join ^<CODE^> ^<SERVER_IP^> [port]
echo     phoenix.bat create [host] [port]
echo.
echo   -----------------------------------------------
echo.
set /p CHOICE="  [1] Join a room  [2] Create a room  : "

if "%CHOICE%"=="1" goto ask_join
if "%CHOICE%"=="2" goto ask_create
goto menu

:ask_join
echo.
set /p CODE="  Enter room code : "
set /p HOST="  Enter server IP  (e.g. 192.168.0.106) : "
set /p PORT="  Enter port       (default 9090)        : "
if "%PORT%"=="" set PORT=9090
echo.
echo   [*] Connecting to %HOST%:%PORT% ...
echo.
"%~dp0phoenix.exe" join %CODE% %HOST% %PORT%
goto end

:ask_create
echo.
set /p HOST="  Enter server IP  (default 127.0.0.1) : "
set /p PORT="  Enter port       (default 9090)       : "
if "%HOST%"=="" set HOST=127.0.0.1
if "%PORT%"=="" set PORT=9090
echo.
"%~dp0phoenix.exe" create %HOST% %PORT%
goto end

:join
if "%~2"=="" (
    echo   [!] Room code required!
    echo   Usage: phoenix.bat join ^<CODE^> ^<SERVER_IP^> [port]
    goto end
)
set JHOST=%~3
set JPORT=%~4
if "%JHOST%"=="" set JHOST=127.0.0.1
if "%JPORT%"=="" set JPORT=9090
"%~dp0phoenix.exe" join %~2 %JHOST% %JPORT%
goto end

:create
set CHOST=%~2
set CPORT=%~3
if "%CHOST%"=="" set CHOST=127.0.0.1
if "%CPORT%"=="" set CPORT=9090
"%~dp0phoenix.exe" create %CHOST% %CPORT%
goto end

:end
echo.
pause
