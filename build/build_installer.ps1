# build_installer.ps1 — build hdll_install.exe, the HDLL installer / verifier.
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File .\build\build_installer.ps1
param([string]$VcVars = "")

$root = Split-Path -Parent $PSScriptRoot
$src  = Join-Path $root "tools\hdll_install\hdll_install.cpp"
$out  = Join-Path $root "build\out"
if (-not (Test-Path -LiteralPath $out)) { New-Item -ItemType Directory -Path $out | Out-Null }

if (-not (Test-Path -LiteralPath $src)) {
    Write-Error "missing source: $src"
    exit 1
}

if ([string]::IsNullOrEmpty($VcVars)) {
    $cands = @(
        "C:\vs\vs\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
    )
    $VcVars = $cands | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
}
if (-not $VcVars -or -not (Test-Path -LiteralPath $VcVars)) {
    Write-Error "vcvars64.bat not found. Pass -VcVars <path-to-vcvars64.bat>."
    exit 1
}

$bat = @"
@echo off
call "$VcVars" >nul
if errorlevel 1 exit /b 1
cd /d "$out"
cl /nologo /O2 /EHsc /std:c++20 /permissive- /utf-8 /DUNICODE /D_UNICODE "$src" /Fe:"$out\hdll_install.exe" /link /SUBSYSTEM:CONSOLE advapi32.lib user32.lib
if errorlevel 1 exit /b 1
echo BUILD_INSTALLER_DONE
"@
$bat = $bat -replace "`n","`r`n"
$batPath = Join-Path $out "build_installer.bat"
[IO.File]::WriteAllText($batPath, $bat, (New-Object Text.UTF8Encoding $false))
& cmd.exe /c "`"$batPath`""
Write-Output ("BAT_EXIT: " + $LASTEXITCODE)
if (Test-Path -LiteralPath "$out\hdll_install.exe") {
    Write-Output ("built: " + (Get-Item -LiteralPath "$out\hdll_install.exe").Length + " bytes")
}
