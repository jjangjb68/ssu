$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
$w64devkitRoot = Join-Path $repoRoot 'tools\w64devkit'
$w64devkitBin = Join-Path $w64devkitRoot 'bin'

if (-not (Test-Path -LiteralPath $w64devkitBin)) {
    throw "w64devkit was not found at $w64devkitBin"
}

if (($env:Path -split ';') -notcontains $w64devkitBin) {
    $env:Path = "$w64devkitBin;$env:Path"
}

$env:W64DEVKIT_HOME = $w64devkitRoot
$env:W64DEVKIT = (Get-Content -LiteralPath (Join-Path $w64devkitRoot 'VERSION.txt') -Raw).Trim()

Write-Host "w64devkit $env:W64DEVKIT loaded from $w64devkitRoot"
Write-Host "CMake: $(cmake --version | Select-Object -First 1)"
Write-Host "GCC: $(g++ --version | Select-Object -First 1)"

