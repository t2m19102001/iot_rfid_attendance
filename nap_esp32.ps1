# Nap firmware vao ESP32 - tu tim cong COM.
# Chay:  powershell -ExecutionPolicy Bypass -File .\nap_esp32.ps1           (nap toan bo - XOA WiFi + the da dang ky)
#        powershell -ExecutionPolicy Bypass -File .\nap_esp32.ps1 -CapNhat  (chi cap nhat chuong trinh - GIU WiFi + the)

param([switch]$CapNhat)

$ErrorActionPreference = 'Stop'
if ($CapNhat) {
  $bin  = Join-Path $PSScriptRoot 'firmware_windows\app_0x10000.bin'
  $addr = '0x10000'
} else {
  $bin  = Join-Path $PSScriptRoot 'firmware_windows\esp32_full_0x0.bin'
  $addr = '0x0'
}
if (-not (Test-Path $bin)) { Write-Host "Khong thay file firmware: $bin" -ForegroundColor Red; exit 1 }

$ports = [System.IO.Ports.SerialPort]::getportnames()
if ($ports.Count -eq 0) {
  Write-Host "KHONG thay cong COM nao." -ForegroundColor Red
  Write-Host "  1. Cam board ESP32 vao may bang cap USB CO DAY DU LIEU (cap chi de sac se khong hien COM)."
  Write-Host "  2. Chua co driver thi cai: chip CH340 -> CH341SER.EXE (wch.cn) | chip CP2102 -> CP210x driver (silabs.com)."
  exit 1
}

$port = $ports[0]
if ($ports.Count -gt 1) {
  Write-Host "Thay nhieu cong: $($ports -join ', ')"
  $pick = Read-Host "Go ten cong cua board (Enter = $port)"
  if ($pick) { $port = $pick }
}

if ($CapNhat) {
  Write-Host "==> CAP NHAT chuong trinh qua $port (giu nguyen WiFi va the da dang ky) ..." -ForegroundColor Cyan
} else {
  Write-Host "==> Nap TOAN BO firmware qua $port ..." -ForegroundColor Cyan
  Write-Host "    Board se quen WiFi va the da dang ky. Chi muon cap nhat thi chay lai voi -CapNhat" -ForegroundColor Yellow
}
Write-Host "    (Dong trang kiem_tra_quet_the.html / Serial Monitor truoc, neu dang mo cong COM)"

python -m esptool --chip esp32 --port $port --baud 921600 write-flash $addr $bin
if ($LASTEXITCODE -ne 0) {
  Write-Host "==> Thu lai voi baud 115200 ..." -ForegroundColor Yellow
  python -m esptool --chip esp32 --port $port --baud 115200 write-flash $addr $bin
}
if ($LASTEXITCODE -eq 0) {
  Write-Host "`nXONG. Board tu khoi dong lai (neu khong, nhan nut EN/RST)." -ForegroundColor Green
  Write-Host "Kiem tra: mo kiem_tra_quet_the.html bang Chrome/Edge, hoac: python -m serial.tools.miniterm $port 115200"
} else {
  Write-Host "`nNap loi. Cong COM co the dang bi chuong trinh khac giu; hoac giu nut BOOT tren board, chay lai lenh, giu them 2 giay roi tha." -ForegroundColor Red
}
