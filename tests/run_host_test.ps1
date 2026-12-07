# Windows/PowerShell version of run_host_test.sh:
# builds gateway/ai.h on the PC and checks it against the Python tools on every session.
#   powershell -ExecutionPolicy Bypass -File tests\run_host_test.ps1 [sessions_dir]
# sessions_dir is relative to tests\ (default ..\ml\mock\sessions).
# Python: $env:PYTHON if set, else the active venv, else "python" (needs numpy).
# Compiler: g++ from PATH, else MSYS2 (C:\msys64\ucrt64\bin\g++.exe).
param([string]$SessionsDir = "..\ml\mock\sessions")
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

if ($env:PYTHON) { $py = $env:PYTHON }
elseif ($env:VIRTUAL_ENV -and (Test-Path "$env:VIRTUAL_ENV\Scripts\python.exe")) { $py = "$env:VIRTUAL_ENV\Scripts\python.exe" }
else { $py = "python" }

$gxx = Get-Command g++ -ErrorAction SilentlyContinue
if ($gxx) { $gxx = $gxx.Source }
elseif (Test-Path "C:\msys64\ucrt64\bin\g++.exe") { $gxx = "C:\msys64\ucrt64\bin\g++.exe" }
else { Write-Output "g++ not found: install MSYS2 (pacman -S mingw-w64-ucrt-x86_64-gcc) or add g++ to PATH"; exit 1 }

# The compiler and the test program need the compiler's folder first in PATH (its DLLs).
# Only for these two commands: that folder may also hold a python without numpy.
$oldPath = $env:PATH
$cxxPath = (Split-Path $gxx) + ";" + $oldPath
$bin = Join-Path $env:TEMP "ai_host_test.exe"
$cOut = Join-Path $env:TEMP "ai_c_out.csv"

$env:PATH = $cxxPath
& $gxx -std=c++17 -O2 -I shim -I ..\gateway ai_host_test.cpp -o $bin
$buildCode = $LASTEXITCODE
$env:PATH = $oldPath
if ($buildCode -ne 0) { Write-Output "build failed"; exit 1 }

$files = Get-ChildItem -Path $SessionsDir -Filter *.csv | Sort-Object Name
if (-not $files) { Write-Output "no .csv files in $SessionsDir"; exit 1 }

$fail = $false
foreach ($f in $files) {
  $env:PATH = $cxxPath
  & $bin $f.FullName | Out-File -FilePath $cOut -Encoding ascii
  $runCode = $LASTEXITCODE
  $env:PATH = $oldPath
  if ($runCode -ne 0) { Write-Output "$($f.Name): test program failed"; $fail = $true; continue }
  $out = & $py compare_with_python.py $cOut $f.FullName
  if ($LASTEXITCODE -ne 0) { $fail = $true }
  Write-Output "$($f.Name): $out"
}
if ($fail) { Write-Output "SOME FAILED"; exit 1 } else { Write-Output "ALL PASS" }
