param([string]$BuildDirectory = (Join-Path $PSScriptRoot 'build'))
$ErrorActionPreference = 'Stop'
# Locate an installed MSVC x64 toolchain, including stand-alone Build Tools.
$programRoots = @(${env:ProgramFiles(x86)}, $env:ProgramFiles)
$roots = @()
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if (Test-Path $vswhere) {
    $roots += @(& $vswhere -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
}
foreach ($root in $programRoots) {
    $roots += @(Get-ChildItem "$root/Microsoft Visual Studio/*/*" -Directory -ErrorAction SilentlyContinue | ForEach-Object FullName)
}
$toolset = $null
foreach ($root in $roots | Select-Object -Unique) {
    $toolset = Get-ChildItem "$root/VC/Tools/MSVC" -Directory -ErrorAction SilentlyContinue |
        Sort-Object { [version]$_.Name } -Descending | Where-Object { Test-Path "$($_.FullName)/bin/Hostx64/x64/cl.exe" } | Select-Object -First 1
    if ($toolset) { $vsRoot = $root; break }
}
if (!$toolset) { throw 'Install Visual Studio Build Tools with Desktop development with C++ (x64).' }
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$registered = Get-ItemPropertyValue 'HKLM:/SOFTWARE/Microsoft/Windows Kits/Installed Roots' KitsRoot10 -ErrorAction SilentlyContinue
if ($registered -and (Test-Path "$registered/Include")) { $sdk = $registered }
$version = Get-ChildItem "$sdk/Include" -Directory | Where-Object { $_.Name -match '^10\.0\.\d+\.\d+$' } |
    Sort-Object { [version]$_.Name } -Descending | Where-Object {
        [version]$_.Name -ge [version]'10.0.22000.0' -and (Test-Path "$sdk/Lib/$($_.Name)/um/x64/winsqlite3.lib")
    } | Select-Object -First 1 -ExpandProperty Name
if (!$version) { throw 'Install the Windows 11 SDK with x64 libraries.' }
$ms = $toolset.FullName
$tools = Join-Path $vsRoot 'Common7/IDE/CommonExtensions/Microsoft/CMake'
$env:PATH = "$ms/bin/Hostx64/x64;$sdk/bin/$version/x64;$tools/CMake/bin;$tools/Ninja;$env:PATH"
$env:INCLUDE = "$ms/include;$sdk/Include/$version/ucrt;$sdk/Include/$version/shared;$sdk/Include/$version/um;$sdk/Include/$version/winrt"
$env:LIB = "$ms/lib/x64;$sdk/Lib/$version/ucrt/x64;$sdk/Lib/$version/um/x64"
if (!(Get-Command cmake.exe -ErrorAction SilentlyContinue) -or !(Get-Command ninja.exe -ErrorAction SilentlyContinue)) {
    throw 'Install C++ CMake tools for Windows in Visual Studio Installer (or add CMake and Ninja to PATH).'
}
& cmake -S $PSScriptRoot -B $BuildDirectory -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& cmake --build $BuildDirectory
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& ctest --test-dir $BuildDirectory --output-on-failure
if ($LASTEXITCODE) { exit $LASTEXITCODE }
Write-Host "Built: $BuildDirectory/ListOfFilms.exe"

