# Puts "Cottontone" in the Start Menu. Run it in an ordinary PowerShell window.
$app = Join-Path $PSScriptRoot "Cottontone.exe"
if (-not (Test-Path $app)) { throw "Run build.ps1 first." }
$to = Join-Path ([Environment]::GetFolderPath("Programs")) "Cottontone.lnk"
$link = (New-Object -ComObject WScript.Shell).CreateShortcut($to)
$link.TargetPath = $app
$link.WorkingDirectory = $PSScriptRoot
$link.Save()
"Made $to"
