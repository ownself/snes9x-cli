[CmdletBinding()]
param(
    [string]$PlatformToolset = 'v142',
    [string]$WindowsSdkVersion = '10.0.19041.0',
    [string]$DirectXSdkDir,
    [switch]$Rebuild,
    [switch]$Package
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$output = Join-Path $root 'build-windows'
New-Item -ItemType Directory -Force $output | Out-Null
if (-not $DirectXSdkDir) { $DirectXSdkDir = Join-Path $output 'directx\DXSDK' }
if (-not (Test-Path (Join-Path $DirectXSdkDir 'Include\XAudio2.h'))) {
    throw 'DirectX June 2010 SDK not found. See docs/build-windows-x64.md or pass -DirectXSdkDir.'
}
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { throw 'MSBuild with C++ tools not found.' }
Push-Location $root
$previousDxSdk = $env:DXSDK_DIR
try {
    & git submodule update --init --recursive
    if ($LASTEXITCODE -ne 0) { throw 'Submodule initialization failed.' }
    $env:DXSDK_DIR = (Resolve-Path $DirectXSdkDir).Path.TrimEnd('\') + '\'
    $target = if ($Rebuild) { 'Rebuild' } else { 'Build' }
    & $msbuild 'win32\snes9xw.sln' "/t:$target" '/p:Configuration=Release Unicode' /p:Platform=x64 "/p:PlatformToolset=$PlatformToolset" "/p:WindowsTargetPlatformVersion=$WindowsSdkVersion" /m:4 /nologo /v:minimal "/flp:logfile=$output\build-x64.log;verbosity=normal;encoding=UTF-8"
    if ($LASTEXITCODE -ne 0) { throw "Build failed. See $output\build-x64.log" }
    if ($Package) {
        # Stage only distribution files; never include settings from local test runs.
        $stage = Join-Path $output 'package-staging'
        New-Item -ItemType Directory -Force $stage | Out-Null
        $files = @('win32\snes9x-x64.exe', 'LICENSE', 'docs\changes.txt',
            'win32\docs\faqs-windows.txt', 'win32\docs\readme-windows.txt', 'data\cheats.bml')
        foreach ($file in $files) { Copy-Item (Join-Path $root $file) $stage -Force }
        Compress-Archive -Path ($files | ForEach-Object { Join-Path $stage (Split-Path $_ -Leaf) }) -DestinationPath "$output\snes9x-win64.zip" -Force
        Write-Host "Package: $output\snes9x-win64.zip"
    }
    Write-Host "Executable: $root\win32\snes9x-x64.exe"
} finally {
    $env:DXSDK_DIR = $previousDxSdk
    Pop-Location
}
