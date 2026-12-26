$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $root "build"
$distDir = Join-Path $root "dist"
$portableDir = Join-Path $distDir "GeoSearchNative_v0.8.2_x64_portable"
$zipPath = Join-Path $distDir "GeoSearchNative_v0.8.2_x64_portable.zip"
$issPath = Join-Path $root "installer\GeoSearchNative_Setup.iss"
$iscc = "C:\Program Files (x86)\Inno Setup 6\ISCC.exe"

if (-not (Test-Path (Join-Path $buildDir "GeoSearchNative.exe"))) {
    throw "GeoSearchNative.exe not found in $buildDir. Build Release first."
}
if (-not (Test-Path (Join-Path $buildDir "geosearch.dll"))) {
    throw "geosearch.dll not found in $buildDir."
}

New-Item -ItemType Directory -Force -Path $distDir | Out-Null
if (Test-Path $portableDir) { Remove-Item -Recurse -Force $portableDir }
New-Item -ItemType Directory -Force -Path $portableDir | Out-Null

Copy-Item (Join-Path $buildDir "GeoSearchNative.exe") $portableDir -Force
Copy-Item (Join-Path $buildDir "geosearch.dll") $portableDir -Force

if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
Compress-Archive -Path (Join-Path $portableDir "*") -DestinationPath $zipPath -CompressionLevel Optimal

if (Test-Path $iscc) {
    & $iscc $issPath
} else {
    Write-Warning "Inno Setup 6 ISCC.exe not found at $iscc; skipped installer build."
}

Write-Host "`n=== Package Output Summary ==="
Get-ChildItem $distDir -File | Select-Object Name, Length, @{Name='KB';Expression={[math]::Round($_.Length/1KB,1)}}, @{Name='MB';Expression={[math]::Round($_.Length/1MB,3)}} | Format-Table -AutoSize
