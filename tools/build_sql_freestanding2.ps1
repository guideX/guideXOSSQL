[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$out = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $out) { throw 'Output directory must be new' }
New-Item -ItemType Directory -Path $out, (Join-Path $out 'temp') -Force | Out-Null
$oldTemp = $env:TEMP; $oldTmp = $env:TMP; $oldTmpDir = $env:TMPDIR
try {
    $env:TEMP = Join-Path $out 'temp'; $env:TMP = $env:TEMP; $env:TMPDIR = $env:TEMP
    $compiler = (Get-Command g++.exe).Source
    $linker = (Get-Command ld.exe).Source
    $nm = (Get-Command nm.exe).Source
    & $compiler --version | Out-File (Join-Path $out 'compiler.txt')
    & $compiler -dumpmachine | Out-File (Join-Path $out 'target.txt')
    & $linker --version | Out-File (Join-Path $out 'linker.txt')
    git -C $root rev-parse HEAD | Out-File (Join-Path $out 'revision.txt')
    $flags = @('-std=c++14','-ffreestanding','-O2','-Wall','-Wextra','-nostdlib',
        '-fno-builtin','-fno-exceptions','-fno-rtti','-DGXOS_BARE_METAL',
        '-DGXOS_SQL_FREESTANDING','-m64','-mcmodel=large','-mno-red-zone',
        '-mno-mmx','-mno-sse','-mno-sse2','-fno-pic','-fno-pie',
        '-mno-stack-arg-probe','-fno-stack-check','-fno-stack-protector','-nostdinc++',
        '-I',(Join-Path $root 'database'),'-I',(Join-Path $root 'database/portable'))
    $units = @('database_format','database_checksum','database_header','database_record_codec',
        'database_wal_codec','database_writable_catalog','database_writable',
        'portable/gx_allocator','portable/gx_array','portable/gx_heap_page_builder',
        'portable/gx_page_codec','portable/gx_recovered_pages','portable/gx_transaction_pages',
        'portable/gx_transaction_page_index','portable/gx_transaction_page_overlay',
        'portable/gx_wal_record','portable/gx_wal_page_image','portable/gx_wal_scan')
    $objects = @()
    foreach ($unit in $units) {
        $obj = Join-Path $out (($unit -replace '/', '_') + '.o')
        $arguments = $flags + @('-c',(Join-Path $root ("database/$unit.cpp")),'-o',$obj)
        Add-Content (Join-Path $out 'commands.log') ('"' + $compiler + '" ' + (($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '))
        $oldPreference = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
        try { & $compiler @arguments 2>&1 | Out-File (Join-Path $out (($unit -replace '/', '_') + '.log')); $code = $LASTEXITCODE }
        finally { $ErrorActionPreference = $oldPreference }
        if ($code -ne 0) { throw "Compilation failed for $unit, see output logs" }
        $objects += $obj
    }
    $linked = Join-Path $out 'writable-engine.o'
    Add-Content (Join-Path $out 'commands.log') ('"' + $linker + '" -r -o "' + $linked + '" ' + (($objects | ForEach-Object { '"' + $_ + '"' }) -join ' '))
    & $linker -r -o $linked @objects
    if ($LASTEXITCODE -ne 0) { throw 'Relocatable engine link failed' }
    & $nm -u $linked | Out-File (Join-Path $out 'undefined.txt')
    & $nm -C $linked | Out-File (Join-Path $out 'symbols.txt')
    Get-ChildItem -LiteralPath $out -File -Filter '*.o' | Get-FileHash -Algorithm SHA256 |
        Export-Csv -NoTypeInformation (Join-Path $out 'objects-sha256.csv')
    Write-Output "Strict engine objects linked at $linked"
} finally {
    $env:TEMP = $oldTemp; $env:TMP = $oldTmp; $env:TMPDIR = $oldTmpDir
}
