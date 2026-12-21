$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\..\..'))
$mod = Split-Path -Parent $PSScriptRoot
$zig = (& (Join-Path $root 'scripts\Get-BuildTools.ps1')).Zig
$output = Join-Path $root 'artifacts\JumpPackRework\test'
New-Item -ItemType Directory -Path $output -Force | Out-Null
$exe = Join-Path $output 'jump_pack_rework_test.exe'
& $zig cc -target x86_64-windows-gnu -std=c11 -O2 -Wall -Werror `
    -I (Join-Path $root 'native\mod-sdk') -I (Join-Path $mod 'src') `
    (Join-Path $PSScriptRoot 'jump_pack_rework_test.c') -o $exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
