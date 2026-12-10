# Build sketch va dong goi firmware vao firmware_windows/ (ban cho Windows).
#
# Chay:
#   powershell -ExecutionPolicy Bypass -File .\build_firmware.ps1            chi build + dong goi
#   powershell -ExecutionPolicy Bypass -File .\build_firmware.ps1 -Nap       build xong nap luon (giu WiFi + the)
#   powershell -ExecutionPolicy Bypass -File .\build_firmware.ps1 -CaiDat    lan dau: tu cai ESP32 core + thu vien
#
# Can: arduino-cli  (cai bang:  winget install ArduinoSA.CLI)

param(
  [switch]$Nap,      # build xong nap app_0x10000.bin (khong xoa WiFi / the da dang ky)
  [switch]$CaiDat    # cai ESP32 core va cac thu vien trong libraries.txt neu chua co
)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

$FQBN         = 'esp32:esp32:esp32'
$CORE_VERSION = '3.3.12'   # trung voi ban da build tren Mac
$BOARD_URL    = 'https://espressif.github.io/arduino-esp32/package_esp32_index.json'

function Fail($msg) { Write-Host $msg -ForegroundColor Red; exit 1 }

# ---------- Tim arduino-cli ----------
$env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
$cli = (Get-Command arduino-cli -ErrorAction SilentlyContinue).Source
if (-not $cli -and (Test-Path 'C:\Program Files\Arduino CLI\arduino-cli.exe')) { $cli = 'C:\Program Files\Arduino CLI\arduino-cli.exe' }
if (-not $cli) {
  Fail "Chua cai arduino-cli. Cai bang lenh:  winget install ArduinoSA.CLI`nroi chay lai:  powershell -ExecutionPolicy Bypass -File .\build_firmware.ps1 -CaiDat"
}

# ---------- Lan dau: cai core + thu vien ----------
if ($CaiDat) {
  Write-Host "==> Cai ESP32 core $CORE_VERSION va thu vien (lan dau mat vai phut)..." -ForegroundColor Cyan
  & $cli config init --overwrite | Out-Null
  & $cli config set board_manager.additional_urls $BOARD_URL
  & $cli core update-index
  & $cli core install "esp32:esp32@$CORE_VERSION"
  if ($LASTEXITCODE -ne 0) { Fail "Cai ESP32 core loi." }
  & $cli lib update-index
  $libs = Get-Content (Join-Path $PSScriptRoot 'libraries.txt') | Where-Object { $_.Trim() -ne '' }
  foreach ($lib in $libs) {
    & $cli lib install $lib.Trim()
    if ($LASTEXITCODE -ne 0) { Fail "Cai thu vien '$lib' loi." }
  }
}

# ---------- Kiem tra core ----------
$dataDir = @(& $cli config get directories.data) | Where-Object { $_ -and $_.Trim() } | Select-Object -First 1
if (-not $dataDir) { $dataDir = Join-Path $env:LOCALAPPDATA 'Arduino15' }
$dataDir = $dataDir.Trim()
$coreDir = Join-Path $dataDir "packages\esp32\hardware\esp32"
if (-not (Test-Path $coreDir) -or -not (Get-ChildItem $coreDir -Directory)) {
  Fail "Chua cai ESP32 core. Chay:  powershell -ExecutionPolicy Bypass -File .\build_firmware.ps1 -CaiDat"
}
$coreVer = (Get-ChildItem $coreDir -Directory | Sort-Object { [version]($_.Name -replace '[^0-9.].*$', '') } | Select-Object -Last 1).Name
if ($coreVer -ne $CORE_VERSION) {
  Write-Host "Canh bao: dang dung ESP32 core $coreVer (du an build voi $CORE_VERSION)." -ForegroundColor Yellow
}

# ---------- Build ----------
Write-Host "==> Dang build (ESP32 core $coreVer)..." -ForegroundColor Cyan
if (-not (Test-Path .\sketch\secrets.h)) {
  Write-Host "LOI: chua co sketch\secrets.h (thong tin Firebase)." -ForegroundColor Red
  Write-Host "     Copy sketch\secrets.example.h thanh sketch\secrets.h roi dien host + secret." -ForegroundColor Yellow
  exit 1
}
& $cli compile --fqbn $FQBN --output-dir build .\sketch
if ($LASTEXITCODE -ne 0) { Fail "`nBuild LOI - xem thong bao loi o tren." }

# ---------- Dong goi ----------
Write-Host "==> Dang dong goi vao firmware_windows\..." -ForegroundColor Cyan
New-Item -ItemType Directory -Force firmware_windows | Out-Null
$bootApp0 = Join-Path $coreDir "$coreVer\tools\partitions\boot_app0.bin"
$copies = [ordered]@{
  'build\sketch.ino.merged.bin'     = 'firmware_windows\esp32_full_0x0.bin'
  'build\sketch.ino.bootloader.bin' = 'firmware_windows\bootloader_0x1000.bin'
  'build\sketch.ino.partitions.bin' = 'firmware_windows\partitions_0x8000.bin'
  'build\sketch.ino.bin'            = 'firmware_windows\app_0x10000.bin'
  $bootApp0                         = 'firmware_windows\boot_app0_0xe000.bin'
}
foreach ($src in $copies.Keys) {
  if (-not (Test-Path $src)) { Fail "Thieu file sau khi build: $src" }
  Copy-Item $src $copies[$src] -Force
}

$app = Get-Item 'firmware_windows\app_0x10000.bin'
Write-Host ""
Write-Host "XONG. Firmware moi trong firmware_windows\  (app $([math]::Round($app.Length / 1KB)) KB)" -ForegroundColor Green
Write-Host "  Cap nhat board (giu WiFi + the):  powershell -ExecutionPolicy Bypass -File .\nap_esp32.ps1 -CapNhat"
Write-Host "  Nap board moi (xoa sach):         powershell -ExecutionPolicy Bypass -File .\nap_esp32.ps1"

# ---------- Nap luon ----------
if ($Nap) {
  Write-Host ""
  & (Join-Path $PSScriptRoot 'nap_esp32.ps1') -CapNhat
}
