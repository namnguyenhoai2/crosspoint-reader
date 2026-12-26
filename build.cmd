@echo off
setlocal

cd /d "%~dp0"

set "PLATFORMIO_CORE_DIR=%USERPROFILE%\.pioarduino"
set "PIO=%PLATFORMIO_CORE_DIR%\penv\Scripts\pio.exe"
set "PATH=%PLATFORMIO_CORE_DIR%\penv\Scripts;%PATH%"

if not exist "%PIO%" (
    echo ERROR: CrossPoint PlatformIO Core not found.
    exit /b 1
)

"%PIO%" --version
"%PIO%" run -e default %*

exit /b %errorlevel%