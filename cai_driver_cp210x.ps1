# Cai driver CP210x cho board ESP32 (chip CP2102).
# Tu tim file CP210x_Universal_Windows_Driver.zip trong Downloads, giai nen va cai.
# Chay:  powershell -ExecutionPolicy Bypass -File .\cai_driver_cp210x.ps1
# Script tu xin quyen Administrator (se hien cua so UAC -> bam Yes).

$ErrorActionPreference = 'Stop'

# --- Tu nang quyen Admin ---
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
         ).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
  Write-Host "==> Dang xin quyen Administrator (bam Yes o cua so UAC)..." -ForegroundColor Cyan
  Start-Process powershell -Verb RunAs -ArgumentList `
    '-NoExit','-ExecutionPolicy','Bypass','-File',"`"$PSCommandPath`""
  exit
}

# --- Tim file zip driver ---
$searchDirs = @("$env:USERPROFILE\Downloads", "$env:USERPROFILE\Desktop", $PSScriptRoot)
$zip = $null
foreach ($d in $searchDirs) {
  if (-not (Test-Path $d)) { continue }
  $f = Get-ChildItem $d -Filter '*CP210x*.zip' -ErrorAction SilentlyContinue |
       Sort-Object LastWriteTime -Descending | Select-Object -First 1
  if ($f) { $zip = $f.FullName; break }
}

$infDir = $null
if ($zip) {
  Write-Host "==> Thay file driver: $zip" -ForegroundColor Cyan
  $infDir = Join-Path $env:TEMP 'cp210x_driver'
  if (Test-Path $infDir) { Remove-Item $infDir -Recurse -Force }
  Expand-Archive -Path $zip -DestinationPath $infDir -Force
} else {
  # Chua co zip: thu tim thu muc da giai nen san
  foreach ($d in $searchDirs) {
    if (-not (Test-Path $d)) { continue }
    $c = Get-ChildItem $d -Directory -Filter '*CP210x*' -ErrorAction SilentlyContinue |
         Select-Object -First 1
    if ($c) { $infDir = $c.FullName; break }
  }
}

if (-not $infDir) {
  Write-Host "KHONG tim thay driver CP210x." -ForegroundColor Red
  Write-Host ""
  Write-Host "Hay tai file nay truoc:" -ForegroundColor Yellow
  Write-Host "  https://www.silabs.com/developer-tools/usb-to-uart-bridge-vcp-drivers"
  Write-Host "  -> chon 'CP210x Universal Windows Driver'"
  Write-Host "Luu file .zip vao thu muc Downloads roi chay lai script nay."
  Read-Host "`nEnter de dong"
  exit 1
}

$infs = Get-ChildItem $infDir -Filter 'silabser.inf' -Recurse -ErrorAction SilentlyContinue
if (-not $infs) { $infs = Get-ChildItem $infDir -Filter '*.inf' -Recurse -ErrorAction SilentlyContinue }
if (-not $infs) {
  Write-Host "Trong '$infDir' khong co file .inf nao." -ForegroundColor Red
  Read-Host "`nEnter de dong"; exit 1
}

Write-Host "==> Dang cai driver..." -ForegroundColor Cyan
foreach ($inf in $infs) {
  Write-Host "    $($inf.FullName)"
  pnputil /add-driver $inf.FullName /install
}

Write-Host "==> Quet lai thiet bi..." -ForegroundColor Cyan
pnputil /scan-devices
Start-Sleep -Seconds 5

Write-Host ""
Write-Host "=== KET QUA ===" -ForegroundColor Cyan
Get-PnpDevice | Where-Object { $_.InstanceId -match 'VID_10C4' } |
  Select-Object Status, Class, FriendlyName | Format-List

$ports = [System.IO.Ports.SerialPort]::getportnames()
if ($ports) {
  Write-Host "THANH CONG - cong COM: $($ports -join ', ')" -ForegroundColor Green
  Write-Host "Gio chay tiep:  .\nap_esp32.ps1"
} else {
  Write-Host "Van chua thay cong COM. Thu rut board ra cam lai." -ForegroundColor Yellow
}

Read-Host "`nEnter de dong"
