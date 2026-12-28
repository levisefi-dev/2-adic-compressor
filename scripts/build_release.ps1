$ErrorActionPreference = "Stop"

$Version = "2.0.0"
$RootDir = Split-Path -Parent $PSScriptRoot
Set-Location $RootDir

Write-Host "=== Archivero 2-Adico v$Version - Build & Release ===" -ForegroundColor Cyan

# 1. Localizar compilador g++ y OpenSSL estático
$GppPath = $null
$OpenSslInclude = $null
$OpenSslLibDir = $null

if (Test-Path "C:\msys64\ucrt64\bin\g++.exe") {
    $GppPath = "C:\msys64\ucrt64\bin\g++.exe"
    $OpenSslInclude = "C:\msys64\ucrt64\include"
    $OpenSslLibDir = "C:\msys64\ucrt64\lib"
} elseif (Test-Path "C:\Strawberry\c\bin\g++.exe") {
    $GppPath = "C:\Strawberry\c\bin\g++.exe"
    $OpenSslInclude = "C:\Strawberry\c\include"
    $OpenSslLibDir = "C:\Strawberry\c\lib"
} else {
    $GppCmd = Get-Command g++.exe -ErrorAction SilentlyContinue
    if ($GppCmd) {
        $GppPath = $GppCmd.Source
    } else {
        throw "No se encontro g++.exe (MSYS2 UCRT64 ni Strawberry Perl)."
    }
}

Write-Host "[1/6] Compilador detectado: $GppPath" -ForegroundColor Green
$GppBinDir = Split-Path -Parent $GppPath
$env:PATH = "$GppBinDir;$env:PATH"

New-Item -ItemType Directory -Force -Path "build" | Out-Null
New-Item -ItemType Directory -Force -Path "release" | Out-Null

# 2. Compilar motor C++17 de forma estática
Write-Host "[2/6] Compilando build\archivero.exe (enlace estatico)..." -ForegroundColor Green
$CommonArgs = @("-std=c++17", "-O2", "-Wall", "-Wextra", "-Isrc")
if ($OpenSslInclude) { $CommonArgs += "-I$OpenSslInclude" }
if ($OpenSslLibDir) { $CommonArgs += "-L$OpenSslLibDir" }

$LibCryptoPath = if ($OpenSslLibDir) { Join-Path $OpenSslLibDir "libcrypto.a" } else { $null }
$LinkArgs = @()
if ($LibCryptoPath -and (Test-Path $LibCryptoPath)) {
    $LinkArgs += $LibCryptoPath
} else {
    $LinkArgs += "-lcrypto"
}
$LinkArgs += @("-lws2_32", "-lcrypt32", "-lbcrypt", "-static-libgcc", "-static-libstdc++", "-static")

$ArchiveroArgs = $CommonArgs + @("src\abc_cipher.cpp", "src\compressor_2adic.cpp", "src\main.cpp", "-o", "build\archivero.exe") + $LinkArgs
& $GppPath @ArchiveroArgs
if ($LASTEXITCODE -ne 0) { throw "Fallo la compilacion de build\archivero.exe" }

# 3. Compilar y ejecutar pruebas C++
Write-Host "[3/6] Compilando y ejecutando build\test_engine.exe..." -ForegroundColor Green
$TestArgs = $CommonArgs + @("src\abc_cipher.cpp", "src\compressor_2adic.cpp", "tests\test_engine.cpp", "-o", "build\test_engine.exe") + $LinkArgs
& $GppPath @TestArgs
if ($LASTEXITCODE -ne 0) { throw "Fallo la compilacion de build\test_engine.exe" }

& "build\test_engine.exe" (Join-Path $RootDir "build\archivero.exe")
if ($LASTEXITCODE -ne 0) { throw "Al menos una prueba de test_engine.exe fallo" }

# 4. Empaquetar GUI con PyInstaller
Write-Host "[4/6] Empaquetando interfaz PyQt6 con PyInstaller..." -ForegroundColor Green
if (Test-Path ".venv\Scripts\python.exe") {
    $PyExe = (Resolve-Path ".venv\Scripts\python.exe").Path
    & $PyExe -m PyInstaller "gui\Archivero2Adico.spec" --distpath "dist" --workpath "build\pyinstaller" --noconfirm
} else {
    $PiCmd = Get-Command pyinstaller -ErrorAction SilentlyContinue
    if (-not $PiCmd) {
        throw "No se encontro pyinstaller. Instala las dependencias con: pip install -r requirements.txt"
    }
    & $PiCmd.Source "gui\Archivero2Adico.spec" --distpath "dist" --workpath "build\pyinstaller" --noconfirm
}
if ($LASTEXITCODE -ne 0) { throw "Fallo PyInstaller" }

Copy-Item -Path "build\archivero.exe" -Destination "dist\Archivero2Adico\archivero.exe" -Force

# 5. Generar ZIP portable
Write-Host "[5/6] Generando paquete portable ZIP..." -ForegroundColor Green
$ZipPath = Join-Path $RootDir "release\Archivero2Adico-v$Version-Windows-Portable.zip"
if (Test-Path $ZipPath) { Remove-Item $ZipPath -Force }
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::CreateFromDirectory(
    (Join-Path $RootDir "dist\Archivero2Adico"),
    $ZipPath,
    [System.IO.Compression.CompressionLevel]::Optimal,
    $false
)

# 6. Compilar instalador con Inno Setup (si está disponible)
Write-Host "[6/6] Buscando Inno Setup (ISCC.exe)..." -ForegroundColor Green
$IsccPath = $null
$IsccCandidates = @(
    "C:\Program Files\Inno Setup 7\ISCC.exe",
    "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
    "C:\Program Files\Inno Setup 6\ISCC.exe"
)
foreach ($c in $IsccCandidates) {
    if (Test-Path $c) { $IsccPath = $c; break }
}
if (-not $IsccPath) {
    $IsccCmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($IsccCmd) { $IsccPath = $IsccCmd.Source }
}

if ($IsccPath) {
    Write-Host "Compilando instalador con $IsccPath..." -ForegroundColor Green
    & $IsccPath "installer\archivero_setup.iss"
    if ($LASTEXITCODE -ne 0) { throw "Fallo la compilacion del instalador Inno Setup" }
} else {
    Write-Warning "ISCC.exe no encontrado; se omitio la creacion del instalador."
}

Write-Host "`n=== Build completado con exito ===" -ForegroundColor Cyan
Get-ChildItem "release" | Select-Object Name, Length | Format-Table -AutoSize
