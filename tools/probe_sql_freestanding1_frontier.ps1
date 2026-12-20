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
$compiler = (Get-Command g++.exe).Source
$flags = @('-std=c++14','-ffreestanding','-O2','-Wall','-Wextra','-nostdlib',
    '-fno-builtin','-fno-exceptions','-fno-rtti','-DGXOS_BARE_METAL',
    '-DGXOS_SQL_FREESTANDING','-m64','-mcmodel=large','-mno-red-zone',
    '-mno-mmx','-mno-sse','-mno-sse2','-fno-pic','-fno-pie',
    '-mno-stack-arg-probe','-fno-stack-check','-fno-stack-protector',
    '-nostdinc++','-I',(Join-Path $root 'database'),'-I',(Join-Path $root 'database/portable'))
& $compiler --version | Out-File (Join-Path $out 'compiler.txt')
& ld.exe --version | Out-File (Join-Path $out 'linker.txt')
$units = @('database_engine','database_file','database_header','database_native_io',
    'database_relational','database_transaction','database_wal','database_buffer',
    'database_catalog','database_heap','database_index','database_page','database_io')
foreach ($unit in $units) {
    $arguments = $flags + @('-c',(Join-Path $root "database/$unit.cpp"),'-o',(Join-Path $out "$unit.o"))
    Add-Content (Join-Path $out 'commands.log') ('"' + $compiler + '" ' + (($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '))
    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        & $compiler @arguments 2>&1 | Out-File (Join-Path $out "$unit.log")
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $previous }
    Add-Content (Join-Path $out 'results.txt') "$unit exit=$code"
}
Write-Output "Diagnostic frontier recorded at $out"
