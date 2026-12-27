# Builds "Cottontone.exe" and build\tests.exe. -Test also runs the tests.
param([switch]$Test, [string]$Filter = "")
$kit = "$PSScriptRoot\..\_toolchain\w64devkit\bin"
if (-not (Test-Path "$kit\g++.exe")) { throw "w64devkit not found in $kit" }
$env:PATH = "$((Resolve-Path $kit).Path);$env:PATH"
Push-Location $PSScriptRoot
try {
    & make.exe -s "-j$env:NUMBER_OF_PROCESSORS"
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
    if (Test-Path build\cottontone.exe) { Copy-Item build\cottontone.exe "Cottontone.exe" -Force }
    if ($Test) {
        & build\tests.exe $Filter
        exit $LASTEXITCODE
    }
} finally { Pop-Location }
