[CmdletBinding()]
param(
    [ValidateSet('opus','snac','encoded')][string]$Codec='opus',
    [ValidateSet('synthetic','device')][string]$SourceA='synthetic',
    [ValidateSet('synthetic','device')][string]$SourceB='synthetic',
    [ValidateSet('builtin','custom')][string]$Aec='builtin',
    [ValidateRange(1,65535)][int]$Port=27654
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'build/Release/owt_p2p_lab.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build the example with build.ps1 first.' }
$config=Get-Content (Join-Path $PSScriptRoot 'build/local.json') -Raw | ConvertFrom-Json
if ($Codec -ne 'opus' -and (!$config.SnacDll -or !$config.SnacAssets)) {
    throw 'Configure the SNAC DLL and model directory with build.ps1 first.'
}
# Paths go through the child process environment so spaces in them are preserved.
$names=@('OWT_LAB_ALGORITHMS_DIR','OWT_LAB_SNAC_DLL','OWT_LAB_SNAC_ASSETS')
$values=@($config.AlgorithmsDir,$config.SnacDll,$config.SnacAssets)
$old=@{}
try {
    for ($i=0; $i -lt $names.Count; ++$i) {
        $old[$names[$i]]=[Environment]::GetEnvironmentVariable($names[$i])
        if ($values[$i]) { [Environment]::SetEnvironmentVariable($names[$i],$values[$i]) }
    }
    $common=@('--address','127.0.0.1','--port',"$Port",'--codec',$Codec,'--aec',$Aec)
    $a=Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe) -ArgumentList (@('--listen','--source',$SourceA)+$common) -PassThru
    $b=Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe) -ArgumentList (@('--connect','--source',$SourceB)+$common) -PassThru
    Write-Output "A PID=$($a.Id), B PID=$($b.Id), port=$Port"
} finally {
    foreach($name in $old.Keys) { [Environment]::SetEnvironmentVariable($name,$old[$name]) }
}

