@echo off
setlocal
set WSL_UTF8=1
title Prepare Ubuntu for NetAssay
cd /d "%~dp0"

rem Windows keeps the names of the installed Linux systems here.
set "distro="
for /f "tokens=2,*" %%a in ('reg query "HKCU\Software\Microsoft\Windows\CurrentVersion\Lxss" /s /v DistributionName 2^>nul ^| findstr /c:"REG_SZ"') do call :found "%%b"
if defined distro goto tools

echo NetAssay measures with Unix tools that run in Ubuntu. Ubuntu is not installed yet.
echo.
echo This will run:   wsl --install -d Ubuntu
echo Windows asks for permission, downloads Ubuntu and may have to restart.
echo Then Ubuntu asks you to choose a user name and a password.
echo.
choice /c YN /m "Install Ubuntu now"
if not "%errorlevel%"=="1" exit /b 1
wsl.exe --install -d Ubuntu
echo.
echo When Ubuntu is ready (restart Windows if you are asked to), open
echo "Prepare Ubuntu for NetAssay" in the Start menu once more.
pause
exit /b 0

:tools
echo Found: %distro%
echo.
rem wsl.exe does not accept a name in quotes, and its own failures are negative numbers.
wsl.exe -d %distro% --exec /usr/bin/bash ./prepare-ubuntu.sh
if not "%errorlevel%"=="0" (
    echo.
    echo Ubuntu is not ready yet. The reason is above.
    pause
    exit /b 1
)
echo.
echo Ubuntu has to restart once, so that the new permission is used.
echo This closes Ubuntu windows that are open.
choice /c YN /m "Restart Ubuntu now"
if "%errorlevel%"=="1" wsl.exe --terminate %distro%
echo.
if /i not "%distro%"=="Ubuntu" echo Enter the name %distro% in the settings of NetAssay.
echo Finished. You can open NetAssay now.
pause
exit /b 0

:found
set "name=%~1"
if /i "%name%"=="Ubuntu" set "distro=Ubuntu"
if not defined distro if /i "%name:~0,6%"=="Ubuntu" set "distro=%name%"
exit /b 0
