[CmdletBinding()]
param(
    [string]$OwtRoot = $env:OWT_ROOT,
    [string]$AlgorithmsDir = $env:OWT_LAB_ALGORITHMS_DIR,
    [string]$SnacDll = $env:OWT_LAB_SNAC_DLL,
    [string]$SnacAssets = $env:OWT_LAB_SNAC_ASSETS
)
$ErrorActionPreference = 'Stop'
$project = $PSScriptRoot
$build = Join-Path $project 'build'
$dui = (Resolve-Path (Join-Path $project '../..')).Path
if (!$OwtRoot -and (Test-Path "$build/local.json")) { $OwtRoot=(Get-Content "$build/local.json" -Raw | ConvertFrom-Json).OwtRoot }
if (!$OwtRoot) { throw 'Pass -OwtRoot pointing to the dev_2026 SDK source checkout.' }
$OwtRoot = (Resolve-Path -LiteralPath $OwtRoot).Path
if (!(Test-Path -LiteralPath "$OwtRoot/out/owt-release-x64/obj/talk/owt/owt.lib")) { throw 'Build the OWT x64 Release SDK first.' }
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -version '[17.0,18.0)' -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio 2022 with x64 C++ tools is required.' }
$msbuild=Join-Path $vs 'MSBuild/Current/Bin/amd64/MSBuild.exe'
$libdir=Join-Path $build dui-libs
New-Item -ItemType Directory -Force -Path $libdir | Out-Null
$originalClFlags = $env:_CL_
try {
  # The framework's legacy C++ sources include GBK string literals.
  $env:_CL_ = "$originalClFlags /source-charset:.936 /wd4828"
  foreach ($name in @('base','duilib')) {
    $intermediate=Join-Path $build "dui-obj-v143-gbk/$name"
    & $msbuild "$dui/$name/$name.vcxproj" /nologo /verbosity:minimal /clp:ErrorsOnly /m:4 /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v143 /p:WindowsTargetPlatformVersion=10.0 "/p:OutDir=$libdir/" "/p:IntDir=$intermediate/" /p:BuildProjectReferences=false
    if ($LASTEXITCODE) { throw "Duilib build failed for $name" }
  }
} finally { $env:_CL_ = $originalClFlags }
& cmake -S $project -B $build -G 'Visual Studio 17 2022' -A x64 "-DOWT_ROOT=$OwtRoot" "-DDUI_LIB_DIR=$libdir"
if ($LASTEXITCODE) { throw 'CMake configuration failed.' }
& cmake --build $build --config Release --parallel 6
if ($LASTEXITCODE) { throw 'Demo build failed.' }
$config = if (Test-Path "$build/local.json") {Get-Content "$build/local.json" -Raw | ConvertFrom-Json} else {
    [pscustomobject]@{OwtRoot='';AlgorithmsDir='';SnacDll='';SnacAssets=''}
}
$config.OwtRoot=$OwtRoot
if ($AlgorithmsDir) { $config.AlgorithmsDir=(Resolve-Path -LiteralPath $AlgorithmsDir).Path }
if ($SnacDll) { $config.SnacDll=(Resolve-Path -LiteralPath $SnacDll).Path }
if ($SnacAssets) { $config.SnacAssets=(Resolve-Path -LiteralPath $SnacAssets).Path }
$config | ConvertTo-Json | Set-Content -Encoding utf8 -LiteralPath "$build/local.json"
Write-Output "Build output: $build/Release"

