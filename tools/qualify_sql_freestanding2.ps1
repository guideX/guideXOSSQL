[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory,
      [Parameter(Mandatory)][string]$HostedDriver)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$out = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $out) { throw 'Output directory must be new' }
$hosted = (Resolve-Path -LiteralPath $HostedDriver).Path
New-Item -ItemType Directory -Path $out, (Join-Path $out 'temp') -Force | Out-Null
$oldTemp = $env:TEMP; $oldTmp = $env:TMP; $oldTmpDir = $env:TMPDIR
function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    Add-Content (Join-Path $out 'qualification-commands.log') ('"' + $Program + '" ' +
        (($Arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '))
    $previous = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try {
        & $Program @Arguments 2>&1 | Tee-Object -FilePath (Join-Path $out 'qualification.log') -Append
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $previous }
    if ($code -ne 0) { throw "Command failed with exit $code" }
}
try {
    $env:TEMP = Join-Path $out 'temp'; $env:TMP = $env:TEMP; $env:TMPDIR = $env:TEMP
    & (Join-Path $PSScriptRoot 'build_sql_freestanding2.ps1') -OutputDirectory (Join-Path $out 'engine')
    $engine = Join-Path $out 'engine/writable-engine.o'
    $undefined = Get-Content (Join-Path $out 'engine/undefined.txt') | Where-Object { $_.Trim() }
    foreach ($line in $undefined) {
        if ($line -notmatch '^\s*U\s+(memcmp|memcpy|memset)\s*$') { throw "Unexpected engine symbol $line" }
    }
    $cxx = (Get-Command g++.exe).Source; $cc = (Get-Command gcc.exe).Source
    $ld = (Get-Command ld.exe).Source; $objdump = (Get-Command objdump.exe).Source
    $flags = @('-std=c++14','-O2','-fno-exceptions','-fno-rtti','-DGXOS_SQL_FREESTANDING','-I',(Join-Path $root 'database'))
    foreach ($pair in @(@('sql_writable_freestanding_test','strict-test'),
                        @('sql_writable_interop_strict','strict-driver'))) {
        $obj = Join-Path $out ($pair[1] + '.o'); $exe = Join-Path $out ($pair[1] + '.exe')
        Invoke-Checked $cxx ($flags + @('-c',(Join-Path $root ('tests/' + $pair[0] + '.cpp')),'-o',$obj))
        Invoke-Checked $cc @($obj,$engine,'-o',$exe,("-Wl,-Map," + (Join-Path $out ($pair[1] + '.map'))))
    }
    $test = Join-Path $out 'strict-test.exe'; $strict = Join-Path $out 'strict-driver.exe'
    Invoke-Checked $test @()
    $entry = Join-Path $out 'bare-entry.o'; $bare = Join-Path $out 'bare.exe'
    $bareFlags = @('-std=c++14','-ffreestanding','-O2','-Wall','-Wextra','-nostdlib',
        '-fno-builtin','-fno-exceptions','-fno-rtti','-DGXOS_BARE_METAL',
        '-DGXOS_SQL_FREESTANDING','-m64','-mcmodel=large','-mno-red-zone',
        '-mno-mmx','-mno-sse','-mno-sse2','-fno-pic','-fno-pie',
        '-mno-stack-arg-probe','-fno-stack-check','-fno-stack-protector','-nostdinc++',
        '-I',(Join-Path $root 'database'))
    Invoke-Checked $cxx ($bareFlags + @('-c',(Join-Path $root 'tests/sql_writable_freestanding_entry.cpp'),'-o',$entry))
    Invoke-Checked $ld @('--no-undefined','--no-insert-timestamp','--subsystem','console',
        '--entry','gx_sql_freestanding_entry','-Map',(Join-Path $out 'bare.map'),'-o',$bare,$entry,$engine)
    Invoke-Checked $objdump @('-p',$bare)
    if ((& $objdump -p $bare) -match 'DLL Name:') { throw 'Bare executable has a DLL import' }
    Invoke-Checked $bare @()
    $a = Join-Path $out 'host-first.gxdb'; $b = Join-Path $out 'strict-first.gxdb'
    Invoke-Checked $hosted @('create',$a,'1')
    Invoke-Checked $strict @('append-crash',$a,'2')
    Invoke-Checked $hosted @('verify',$a,'2')
    Invoke-Checked $hosted @('append-crash',$a,'3')
    Invoke-Checked $strict @('verify',$a,'3')
    Invoke-Checked $strict @('append',$a,'4')
    Invoke-Checked $hosted @('verify',$a,'4')
    Invoke-Checked $strict @('create',$b,'1')
    Invoke-Checked $hosted @('append',$b,'2')
    Invoke-Checked $strict @('verify',$b,'2')
    $artifacts = @(Get-ChildItem -LiteralPath $out -File |
        Where-Object { $_.Name -ne 'artifacts-sha256.csv' })
    $artifacts | Get-FileHash -Algorithm SHA256 |
        Export-Csv -NoTypeInformation (Join-Path $out 'artifacts-sha256.csv')
} finally {
    $env:TEMP = $oldTemp; $env:TMP = $oldTmp; $env:TMPDIR = $oldTmpDir
}
