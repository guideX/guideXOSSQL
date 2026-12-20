[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$out = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $out) { throw 'Output directory must be new' }
New-Item -ItemType Directory -Path $out | Out-Null
$temp = Join-Path $out 'temp'
New-Item -ItemType Directory -Path $temp | Out-Null
$env:TEMP = $temp
$env:TMP = $temp
$env:TMPDIR = $temp
$env:GX_SQL_FIXTURE_ROOT = $temp
$compiler = (Get-Command g++.exe).Source
$nm = (Get-Command nm.exe).Source
$log = Join-Path $out 'commands.log'
function Invoke-CheckedCompiler([string]$Program, [string[]]$Arguments) {
    Add-Content -LiteralPath $log -Value ('"' + $Program + '" ' + (($Arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '))
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Command failed with exit code $LASTEXITCODE" }
}
& $compiler --version | Out-File (Join-Path $out 'compiler-version.txt')
$flags = @('-std=c++14','-ffreestanding','-O2','-Wall','-Wextra','-nostdlib',
    '-fno-builtin','-fno-exceptions','-fno-rtti','-DGXOS_BARE_METAL',
    '-DGXOS_SQL_FREESTANDING','-m64','-mcmodel=large','-mno-red-zone',
    '-mno-mmx','-mno-sse','-mno-sse2','-fno-pic','-fno-pie',
    '-mno-stack-arg-probe','-fno-stack-check','-fno-stack-protector',
    '-nostdinc++','-I', (Join-Path $root 'database'))
$objects = @()
foreach ($source in @('database/database_format.cpp','database/database_checksum.cpp',
                       'database/database_header.cpp','tests/database_freestanding_header_test.cpp')) {
    $object = Join-Path $out ([IO.Path]::GetFileNameWithoutExtension($source) + '.o')
    Invoke-CheckedCompiler $compiler ($flags + @('-c',(Join-Path $root $source),'-o',$object))
    $objects += $object
}
& $nm -u @objects | Out-File (Join-Path $out 'undefined-symbols.txt')
if ($LASTEXITCODE -ne 0) { throw 'Symbol inspection failed' }
# Hosted runner supplies process startup and memory primitives. This is a
# strict-compiled codec test, not a freestanding engine executable.
$exe = Join-Path $out 'header-test.exe'
Invoke-CheckedCompiler $compiler ($objects + @(('-Wl,-Map,' + (Join-Path $out 'header-test.map')),'-o',$exe))
& $exe
if ($LASTEXITCODE -ne 0) { throw "Header test failed with exit code $LASTEXITCODE" }
$files = Get-ChildItem -LiteralPath $out -File | Where-Object Name -ne 'sha256.txt'
$files | Get-FileHash -Algorithm SHA256 |
    Format-Table -AutoSize | Out-File (Join-Path $out 'sha256.txt') -Width 300
Write-Output "Header codec test passed. Evidence at $out"
