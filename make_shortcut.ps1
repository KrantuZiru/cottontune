# Puts "Cottontune" in the Start Menu. Run it in an ordinary PowerShell window.
$app = Join-Path $PSScriptRoot "Cottontune.exe"
if (-not (Test-Path $app)) { throw "Run build.ps1 first." }
$to = Join-Path ([Environment]::GetFolderPath("Programs")) "Cottontune.lnk"
$link = (New-Object -ComObject WScript.Shell).CreateShortcut($to)
$link.TargetPath = $app
$link.WorkingDirectory = $PSScriptRoot
$link.Save()
"Made $to"
