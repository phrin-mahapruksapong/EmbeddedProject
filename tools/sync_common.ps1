# Windows/PowerShell version of sync_common.sh:
# copy common/messages.h into both sketch folders (Arduino only compiles files inside a sketch folder)
#   powershell -ExecutionPolicy Bypass -File tools\sync_common.ps1
$root = Split-Path -Parent $PSScriptRoot
Copy-Item "$root\common\messages.h" "$root\node\messages.h" -Force
Copy-Item "$root\common\messages.h" "$root\gateway\messages.h" -Force
Write-Output "messages.h synced to node/ and gateway/"
