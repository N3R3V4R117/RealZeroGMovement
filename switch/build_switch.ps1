#Requires -Version 5.1
[CmdletBinding()]
param(
    [string] $Game = 'C:\Program Files (x86)\Steam\steamapps\common\Starfield',
    [string] $Imports = (Join-Path $Game 'Data\Source\Scripts'),
    [string] $Python = 'python'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$tools = Join-Path $Game 'Tools'
$archive = Join-Path $tools 'Archive2\Archive2.exe'
$compiler = Join-Path $tools 'Papyrus Compiler\PapyrusCompiler.exe'
$assembler = Join-Path $tools 'Papyrus Compiler\PapyrusAssembler.exe'
$flags = Join-Path $Imports 'Starfield_Papyrus_Flags.flg'
foreach ($file in @($archive,$compiler,$assembler,$flags,(Join-Path $Imports 'Actor.psc'))) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing $file" }
}
$work = Join-Path $root ('build\switch-' + [guid]::NewGuid().ToString('N'))
$stage = Join-Path $work 'Data'
$scripts = Join-Path $stage 'Scripts'
$check = Join-Path $work 'extracted'
$pex = Join-Path $scripts 'RZG_SwitchQuest.pex'
$name = 'RealZeroGSwitch - Main.ba2'
$ba2 = Join-Path $work $name
New-Item -ItemType Directory -Force -Path $scripts,$check | Out-Null
function Invoke-SwitchArchive([string]$Arguments, [string]$Step) {
    $log = Join-Path $work ($Step + '.txt')
    $errlog = Join-Path $work ($Step + '.err')
    $proc = Start-Process -FilePath $archive -ArgumentList $Arguments -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput $log -RedirectStandardError $errlog
    if ($proc.ExitCode -ne 0) {
        Get-Content -LiteralPath $log,$errlog
        throw "Archive2 failed during $Step"
    }
}
Push-Location -LiteralPath $PSScriptRoot
try {
    & $compiler RZG_SwitchQuest.psc "-i=$PSScriptRoot;$Imports" "-o=$scripts" "-f=$flags" -optimize -release -final
    if ($LASTEXITCODE -ne 0) { throw 'Switch script failed to compile' }
} finally { Pop-Location }
Invoke-SwitchArchive ('"{0}" -root="{1}" -create="{2}" -format=General -compression=None' -f $pex,$stage,$ba2) 'create'
Invoke-SwitchArchive ('"{0}" -extract="{1}"' -f $ba2,$check) 'extract'
$actual = Get-ChildItem -LiteralPath $check -Recurse -File
$expected = Join-Path $check 'scripts\rzg_switchquest.pex'
if (@($actual).Count -ne 1 -or $actual.FullName -ne $expected -or (Get-FileHash -LiteralPath $expected).Hash -ne (Get-FileHash -LiteralPath $pex).Hash) {
    throw 'Compiled script did not round-trip at the expected archive path'
}
Push-Location -LiteralPath (Split-Path -Parent $expected)
try {
    & $assembler RZG_SwitchQuest -D
    if ($LASTEXITCODE -ne 0) { throw 'Could not check compiled quest' }
    $instructions = Get-Content -LiteralPath 'RZG_SwitchQuest.disassemble.pas' -Raw
    if ($instructions -notmatch '\.property ModeSwitch weapon auto' -or
        $instructions -notmatch 'CallMethod RegisterForRemoteEvent .*"OnItemEquipped"' -or
        $instructions -notmatch 'CallMethod GetItemCount pilot ' -or
        $instructions -notmatch 'CallMethod AddItem pilot .* 1 True' -or
        $instructions -notmatch 'CallMethod UnequipItem akSender .* False True' -or
        [regex]::Matches($instructions, '(?i)\bCallMethod\s+UnequipItem\b').Count -ne 1 -or $instructions -match '(?i)\b(EquipItem|UnequipAll|UnequipItemSlot|RemoveItem|SetValue)\b') {
        throw 'Unexpected equipment commands'
    }
} finally { Pop-Location }
& $Python (Join-Path $PSScriptRoot 'build_records.py')
if ($LASTEXITCODE -ne 0) { throw 'Switch records failed validation' }
Copy-Item -LiteralPath $ba2 -Destination (Join-Path $root "Data\$name") -Force
Write-Output "Verified switch plugin and Archive2 round trip in $work"
