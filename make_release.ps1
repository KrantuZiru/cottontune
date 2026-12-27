# Packs the downloads for other people into build\release: a small one, and one with the voice changer.
param([Parameter(Mandatory)][string]$Version)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$kit = (Resolve-Path "$PSScriptRoot\..\_toolchain\w64devkit\bin").Path
$env:PATH = "$kit;$env:PATH"
& make.exe -s -C $PSScriptRoot "-j$env:NUMBER_OF_PROCESSORS"
if ($LASTEXITCODE -ne 0) { throw "build failed" }
$out = "$PSScriptRoot\build\release"
if (Test-Path $out) { Remove-Item $out -Recurse -Force }

# What onnxruntime.dll needs from Visual C++ and isn't on every PC. Microsoft lets an app bring these files along.
$runtime = Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64\*.CRT" -Directory | Sort-Object FullName | Select-Object -Last 1
if (-not $runtime) { throw "Visual Studio's redistributable files were not found" }

foreach ($kind in "small", "voice-changer") {
    $app = "$out\$kind\Cottontune"
    New-Item -ItemType Directory "$app\licences" -Force | Out-Null
    Copy-Item "$PSScriptRoot\build\cottontune.exe" "$app\Cottontune.exe"      # not the one in this folder, which may be running
    Copy-Item "$PSScriptRoot\docs\READ ME FIRST.txt" $app
    Copy-Item "$PSScriptRoot\docs\licences.md" "$app\licences\Overview.txt"
    if ($kind -eq "small") { Copy-Item "$PSScriptRoot\third_party\licences\MinGW-w64.txt" "$app\licences" }
    else {
        Copy-Item "$PSScriptRoot\third_party\licences\*.txt" "$app\licences"
        New-Item -ItemType Directory "$app\voice" | Out-Null
        # The parts for RVC voices, and the small ones for HSVC voices, by name, so that nothing else that is in the folder can
        # slip in. The app fetches the large ones for HSVC (750 MB) when someone asks for them.
        Copy-Item "$PSScriptRoot\voice\onnxruntime.dll", "$PSScriptRoot\voice\DirectML.dll", "$PSScriptRoot\voice\contentvec.bin" "$app\voice"
        Get-ChildItem "$PSScriptRoot\voice" -File | Where-Object Name -Match '^(listen_v[12]_\d+\.onnx|v[12]_\d+_(pitch|plain)(_\d+\.onnx|\.txt)|hsvc_(words|pitch|sing)_\d+\.onnx|hsvc_sing\.txt|hsvc_(words|pitch)_recipe\.txt|hsvc_pitch_start\.bin)$' | Copy-Item -Destination "$app\voice"
        foreach ($f in "msvcp140.dll", "msvcp140_1.dll", "vcruntime140.dll", "vcruntime140_1.dll") { Copy-Item "$($runtime.FullName)\$f" "$app\voice" }
    }
    $zip = "$out\Cottontune-$Version-$kind.zip"
    [IO.Compression.ZipFile]::CreateFromDirectory("$out\$kind", $zip, "Optimal", $false)
    "{0}  {1:N1} MB  {2}" -f (Get-FileHash $zip).Hash.ToLower(), ((Get-Item $zip).Length / 1MB), (Split-Path $zip -Leaf)
}
