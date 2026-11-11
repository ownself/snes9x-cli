[CmdletBinding()]
param([string]$Configuration = 'Release')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$build = Join-Path $root 'build-windows\cli'
& cmake -S "$root\cli" -B $build -G 'Visual Studio 16 2019' -A x64
if ($LASTEXITCODE -ne 0) { throw 'CLI configuration failed' }
& cmake --build $build --config $Configuration -j 4
if ($LASTEXITCODE -ne 0) { throw 'CLI build failed' }
Write-Host "CLI: $build\$Configuration\snes9x-cli.exe"
