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
set "BUILD_RESULT=%errorlevel%"
if not "%BUILD_RESULT%"=="0" exit /b %BUILD_RESULT%

powershell.exe -NoProfile -NonInteractive -Command ^
    "$ErrorActionPreference = 'Stop';" ^
    "$source = Join-Path $PWD '.pio\build\default';" ^
    "$backup = Join-Path $PWD 'firmware-backups\default';" ^
    "$image = Join-Path $source 'firmware.bin';" ^
    "$factory = Join-Path $source 'firmware.factory.bin';" ^
    "if (!(Test-Path -LiteralPath $image -PathType Leaf) -or !(Test-Path -LiteralPath $factory -PathType Leaf)) { throw 'Firmware backup failed: expected both firmware images.' };" ^
    "[IO.Directory]::CreateDirectory($backup) | Out-Null;" ^
    "$stamp = Get-Date -Format 'yyyy-MM-dd_HH-mm-ss';" ^
    "$prefix = $stamp; $sequence = 1;" ^
    "while ($true) {" ^
    "    $imageBackup = Join-Path $backup ($prefix + '_firmware.bin');" ^
    "    $factoryBackup = Join-Path $backup ($prefix + '_firmware.factory.bin');" ^
    "    if (!(Test-Path -LiteralPath $imageBackup) -and !(Test-Path -LiteralPath $factoryBackup)) { break };" ^
    "    $sequence++; $prefix = '{0}-{1:00}' -f $stamp, $sequence;" ^
    "};" ^
    "[IO.File]::Copy($image, $imageBackup);" ^
    "try { [IO.File]::Copy($factory, $factoryBackup) } catch { Remove-Item -LiteralPath $imageBackup; throw };" ^
    "Write-Host ('Firmware backup: ' + (Join-Path $backup ($prefix + '_*')));"
exit /b %errorlevel%
