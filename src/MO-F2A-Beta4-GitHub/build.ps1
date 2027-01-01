#requires -Version 7.0
# Build outside the source tree. No game installation is needed.
[CmdletBinding()]
param([string]$OutputRoot = [IO.Path]::GetTempPath(), [switch]$Test)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$project=$PSScriptRoot
$vsPaths = @(
    foreach ($root in @([Environment]::GetFolderPath('ProgramFilesX86'), [Environment]::GetFolderPath('ProgramFiles'))) {
        Join-Path $root 'Microsoft Visual Studio\2022\BuildTools'
    }
)
$vs = $vsPaths | Where-Object { Test-Path -LiteralPath (Join-Path $_ 'VC\Tools\MSVC') } | Select-Object -First 1
$sdk = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Windows Kits\10'
$kit = '10.0.26100.0'
$msvc = $null
if ($vs) {
    $msvc = Get-ChildItem -LiteralPath (Join-Path $vs 'VC\Tools\MSVC') -Directory |
        Where-Object { $_.Name -match '^14\.[34][0-9]\.\d+$' } |
        Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
}
$missing = @(
    if (-not $msvc) { 'MSVC v143' } else {
        foreach ($part in 'bin\Hostx64\x86\cl.exe','bin\Hostx64\x86\link.exe','include\array','lib\x86\libcmt.lib') {
            if (-not (Test-Path -LiteralPath (Join-Path $msvc.FullName $part) -PathType Leaf)) { $part }
        }
    }
    foreach ($part in "Include\$kit\um\Windows.h","Include\$kit\ucrt\stdio.h","Include\$kit\shared\winapifamily.h",
                      "Lib\$kit\um\x86\kernel32.lib","Lib\$kit\ucrt\x86\libucrt.lib") {
        if (-not (Test-Path -LiteralPath (Join-Path $sdk $part) -PathType Leaf)) { $part }
    }
)

if ($missing.Count) { throw ("Missing build dependencies: "+($missing -join ', ')) }
$work=(New-Item -ItemType Directory -Path (Join-Path $OutputRoot ('MO-F2A-'+[guid]::NewGuid().ToString('N')))).FullName
$vc = $msvc.FullName
$bin = Join-Path $vc 'bin\Hostx64\x86'
$old = @{}
foreach ($key in 'Path','INCLUDE','LIB','CL','_CL_','LINK','_LINK_','TMP','TEMP') {
    $old[$key] = [Environment]::GetEnvironmentVariable($key, 'Process')
}
Push-Location -LiteralPath $work
try {
    $env:Path = "$bin;$env:WINDIR\System32;$env:WINDIR"
    $env:INCLUDE = "$vc\include;$sdk\Include\$kit\shared;$sdk\Include\$kit\ucrt;$sdk\Include\$kit\um"
    $env:LIB = "$vc\lib\x86;$sdk\Lib\$kit\um\x86;$sdk\Lib\$kit\ucrt\x86"
    $env:TEMP = $work
    $env:TMP = $work
    foreach ($key in 'CL','_CL_','LINK','_LINK_') { [Environment]::SetEnvironmentVariable($key, $null, 'Process') }
    $compiler = Join-Path $bin 'cl.exe'

    $flags=@('/nologo','/std:c++17','/W4','/WX','/EHsc','/utf-8','/MT','/O2','/permissive-')
    $ld=@('/link','/MACHINE:X86','/INCREMENTAL:NO','/OPT:NOREF')
    $output='MOF2ATest.dll'
    & $compiler @flags /DMO_DUO_C3 /DMO_BETA (Join-Path $project 'src\special_plugin.cpp') /LD "/Fe$output" @ld
    if ($LASTEXITCODE) { throw 'Plugin build failed' }
    $exe = Join-Path $work $output
    $image = [IO.File]::ReadAllBytes($exe)
    $pe = [BitConverter]::ToInt32($image, 60)
    if ([BitConverter]::ToUInt32($image, $pe) -ne 0x4550 -or
        [BitConverter]::ToUInt16($image, $pe+4) -ne 0x14C -or
        [BitConverter]::ToUInt16($image, $pe+24) -ne 0x10B) { throw 'Expected I386 PE32' }

    $dll=Join-Path $work 'MOF2A-Private.dll'
    [IO.File]::Move($exe,$dll)
    Write-Output "Plugin: $dll"
    if ($Test) {
        & $compiler @flags (Join-Path $project 'tests\x86_peers.cpp') /Fex86_peers.exe @ld
        if ($LASTEXITCODE) { throw 'Test build failed' }
        $peer=Join-Path $work 'x86_peers.exe'
        & $peer
        if ($LASTEXITCODE) { throw 'Peer simulation failed' }
        @('[Settings]','PlayerCount=1','AIPlayers=1','Scenario=spawnmap.ini','UIGameMode=Standard',
            'IsSpectator=False') | Set-Content solo.ini -Encoding ascii
        @('[Hotkey]','HealthNav=113','View2=369','ToggleAlliance=65') | Set-Content staged.ini -Encoding ascii
        & $peer --beta3 solo.ini staged.ini
        if ($LASTEXITCODE) { throw 'Room simulation failed' }
        @('[Hotkey]','View2=113','ToggleAlliance=65') | Set-Content default.ini -Encoding ascii
        @('[Settings]','PlayerCount=2','AIPlayers=4','Protocol=2','Scenario=spawnmap.ini','UIGameMode=Standard',
            'IsSpectator=False','GameID=1','[Tunnel]','Ip=example.invalid','Port=1',
            '[Other1]','IsSpectator=False') | Set-Content room.ini -Encoding ascii
        $private='MOF2A-Private.dll'
        $solo='MOF2A-Solo.dll'
        $cases=@{missing=@(); both=@($private,$solo); other=@($private,'Other.dll')
            legacy=@($private,'MOF2ABeta3.dll'); renamed=@('MOF2A.dll'); private=@($private); solo=@($solo)}
        foreach($key in $cases.Keys){
            $dir=New-Item -ItemType Directory -Path $key
            foreach($name in $cases[$key]){
                [IO.File]::WriteAllBytes((Join-Path $dir.FullName $name),[byte[]]@())
            }
        }
        & $peer --direct default.ini room.ini .
        if ($LASTEXITCODE) { throw 'Direct mode tests failed' }
    }
} finally {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $old[$key], 'Process') }
    Pop-Location
}
