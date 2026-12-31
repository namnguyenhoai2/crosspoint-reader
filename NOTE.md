pio run -e default

pio run -e default -t upload


pio device list
--upload-port COM5
# fix long path
New-ItemProperty -Path "HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem" -Name "LongPathsEnabled" -Value 1 -PropertyType DWORD -Force


Get-ItemPropertyValue -Path "HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem" -Name "LongPathsEnabled"




$env:PLATFORMIO_CORE_DIR = "$env:USERPROFILE\.pio-crosspoint"

$env:PATH = "$env:PLATFORMIO_CORE_DIR\penv\Scripts;$env:PATH"


pio --version

# fix build


$env:PLATFORMIO_CORE_DIR = "$env:USERPROFILE\.pio-crosspoint"

uv venv --python 3.13 --seed "$env:PLATFORMIO_CORE_DIR\penv"

uv pip install --python "$env:PLATFORMIO_CORE_DIR\penv\Scripts\python.exe" "pioarduino==6.1.19"

& "$env:PLATFORMIO_CORE_DIR\penv\Scripts\pio.exe" --version

& "$env:PLATFORMIO_CORE_DIR\penv\Scripts\pio.exe" pkg install -e default
& "$env:PLATFORMIO_CORE_DIR\penv\Scripts\pio.exe" run -e default

# build
.\build.cmd
.\build.cmd -t clean
.\build.cmd -j 8
.\build.cmd -j 10



/ide