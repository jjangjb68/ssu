$ErrorActionPreference = 'Stop'

. "$PSScriptRoot\dev-env.ps1"

$repoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $repoRoot
try {
    cmake -S . -B build -G Ninja
    if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed" }
    cmake --build build
    if ($LASTEXITCODE -ne 0) { throw "Build failed" }
    ctest --test-dir build --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw "Tests failed" }
    .\build\iitm_validator.exe data\raw\SHA256SUMS
    if ($LASTEXITCODE -ne 0) { throw "Metadata validation failed" }
} finally {
    Pop-Location
}
