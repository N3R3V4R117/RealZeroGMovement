#Requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateSet('Validate','Install','Rollback')]
    [string] $Mode = 'Validate',
    [string] $GamePath = 'C:\Program Files (x86)\Steam\steamapps\common\Starfield'
)
$ErrorActionPreference = 'Stop'
$versions = @{
    '3D9E4DF59C52A20F42692B1182699C5DEED152B63C138098E44A26CCFF05EC29' = '1.1.2'
    'BAE66D706381DE9E0937A335CF781E75FE9D8D73A5F45644BEEF2020CF128C0F' = '1.1.2.2'
    'A9F5107562227A3463DAE91BD1751B3515932D53E5AA9E29C0AD1E8A4711DCEE' = '1.1.3'
    '76F6CA8F0A67533AAF4A34102C358DCC3F8E18A7CE395D0E4F1E0107F79A5666' = '1.1.4'
    '9A37D282CBD3D28E26B12FEDC2202695D016AF1F3A44F8C1C36B2373A4906DEE' = '1.1.5'
    '653A388829BBB384ECDDC91949F3D30E45A5E99CB0DD35521F60BE358061D8CE' = '1.1.6'
    '973392A944031797DB8B8E6E49C7FB317C903B26FD490394CDF7D1A9D4A65201' = '1.1.7'
    '5B09C26247D2853759DB5819B075B9DB8A56CFF9938F5A744C350E8ECD7620F9' = '1.1.8'
    'EB73EA9DC993C2F1DFCA7501E4E99C5C40E11322F84D36EC90C928F42DBBC458' = '1.1.9'
    'BB1DF3CAD13169D5CBB82BEEA904654C40EF483F9E884CD3ADD14B874BE1BD38' = '1.1.10'
    'DD0DDAEC7E46C84A8B3AFB5A003C1E06368518BDC71632C6673BB8BE4EDF2C22' = '1.1.11'
    'E41651AD7A1A1DC4C67EEB25A8767CC6E6021E94D0D1C1A7DFC07BA591D2AAC5' = '1.1.11 EVA R1'
    'ECF2C4710B23F297463A7618DC6C79DEB21F716EA749D577FC21840BB3322007' = '1.1.12'
    '2BAD3BD0C415E54CA41916418193D7194FFB0D29949052A7254D7670FB19E344' = '1.1.13'
    'B8E1BD270845BA425A1EC9EF12FF2807B9D271B72ED8A3DD06CE9393687FFEE1' = '1.1.14'
    '9C3D9E3D0E0C0C291CCA08298120F60EAA6E160E5DF12333CC77B6142B9914BA' = '1.1.15'
    '3410691AF5EBF7599A85C8E14968D7C5F4CEEC56ED194D3DE8975319B4D74AC7' = '1.1.16'
    '2466531B445D7B819AF04F3BD0C9C6696017AEFC0770D7886B0D7F783A7D5A26' = '1.1.17'
    '0A92F00AA2386B09D8E63A799EFDC63013A2D186EEDA9093A85349656C7AFBD3' = '1.1.18'
    '5D04053213B7D7BF9F1A3AAC6E70829B911D299CF1E139DCCE8188707B8D494B' = '1.1.19'
    '775068B6CBF0778080BA1AA5C185AE20E48309FF3490D470B42EE420D23671B6' = '1.1.20'
    '56D3FA399AB39856B7827F67451F74C966AF3E4699B34FA16593D0E057D4C5F2' = '1.1.21'
    '01FF26448533EA6953C86FB08579ACA3E8A4258C0A390861F8A02312413E5A4C' = '1.1.22'
    '81ECD18C123DF8F4EA78169EC1D192519DA001BFE3F6687CF0E66B41CE9879DF' = '1.1.23'
    '5CD6BC37121D2F1428A368AD483772D87A2CDF3F11908D44AA4E531504AE17C9' = '1.1.24'
    'A496BF8073212FF5A53B8822D023D87A00FF85138FBF47B5ED915A2FECCC5F9A' = '1.1.25'
    'E2234A8827888AFF6423B5CCC64E5A7680F61E1C2A82AE4000D22B5487265F85' = '1.1.26'
    'A93432DA7B8B32C13B1A8A77959484A6508C4E59EA2BD15D1C546B02BE2841C6' = '1.1.27'
}
# Only byte-exact, previously shipped defaults qualify for migration.
$stockInis = @(
    '326972C5B704B96FEC513ECC4B7FF64A320BAE38BA98A4DB77C534370CCED566'
    '6598CB80A32851270EA5B2960738B36327A46E23AED3DEFC0F7E3AE348D9D7F4'
    'DF05FE7721092BC77AA053B265C52E306E60C2761A9B7183C4871FC0C46A3EAE'
    'D2314FE6CDA8BACB4142B0936AD27D65706F1029FD114A935EAEB4BC6BBBD983'
    'A29C92022ABFAC5BBA8E1A7E7C7FD10425518F27794F79B98093F874448EBDD7'
    '3453656BA7DD96162EB4AEE3E942E6FDB77101366FA098D7216E88FDB5C99805'
)
$hotkeyIni = '6335FE961F333D7F85331FD88A29FA0ABD6C182CF261C94B5E07919147EC7A18'
$root = (Get-Item -LiteralPath $GamePath).FullName
if ($root -ne [IO.Path]::GetPathRoot($root)) { $root = $root.TrimEnd('\') }
$relative = 'Data\SFSE\Plugins\RealZeroGMovement.dll'
$live = Join-Path $root $relative
$package = Join-Path $PSScriptRoot $relative
$backup = Join-Path $PSScriptRoot 'RealZeroGMovement.previous.bak'
$receipt = Join-Path $PSScriptRoot 'RealZeroGMovement.upgrade.json'
$liveIni = [IO.Path]::ChangeExtension($live, 'ini')
$packageIni = [IO.Path]::ChangeExtension($package, 'ini')
$backupIni = Join-Path $PSScriptRoot 'RealZeroGMovement.previous.ini.bak'

function Assert-GameClosed {
    if (Get-Process -Name Starfield,sfse_loader -ErrorAction SilentlyContinue) {
        throw 'Close Starfield and the SFSE loader first.'
    }
}

function Get-PluginHash([string]$Path) {
    if (-not [IO.File]::Exists($Path)) { throw "Missing file at $Path" }
    if ([IO.File]::GetAttributes($Path) -band [IO.FileAttributes]::ReparsePoint) {
        throw "Refusing to replace a linked file at $Path"
    }
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

function Write-NewFile($Path, [byte[]]$Bytes) {
    $stream = [IO.File]::Open($Path, 'CreateNew', 'Write', 'None')
    try { $stream.Write($Bytes, 0, $Bytes.Length) }
    finally { $stream.Dispose() }
}

if ($Mode -ne 'Validate') { Assert-GameClosed }
if ($Mode -eq 'Rollback') {
    # Recovery needs only the backups, receipt and manifest. Match the control.ps1
    # runtime pin to avoid restoring an incompatible DLL after a game update.
    $exeHash = '7E9ADB1414A8E1B325E5E1F097B9B17B78DEB7EEBEDA37A333351A43A60F9D28'
    if ((Get-PluginHash (Join-Path $root 'Starfield.exe')) -ne $exeHash) {
        throw 'Starfield.exe differs from the supported Steam 1.16.244.0 build. No changes made.'
    }
} else {
    & (Join-Path $PSScriptRoot 'control.ps1') -Mode Validate -GamePath $root
}
$checks = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'checksums.json') -Raw | ConvertFrom-Json
foreach ($ext in 'dll', 'ini') {
    if ($checks.$ext -isnot [string] -or $checks.$ext -notmatch '\A[a-f0-9]{64}\z') {
        throw "Invalid $ext checksum in checksums.json"
    }
}
$releaseHash = $checks.dll
if ($checks.ini -ne $hotkeyIni -or $versions.ContainsKey($releaseHash) -or ($Mode -ne 'Rollback' -and (Get-PluginHash $package) -ne $releaseHash)) {
    throw 'Expected a verified 1.1.28 package.'
}
$current = Get-PluginHash $live
if ($current -ne $releaseHash -and -not $versions.ContainsKey($current)) {
    throw 'Unknown installed DLL. No changes made.'
}

# Each extracted folder keeps one specific upgrade path, even after rollback.
$previousHash = $current
if (Test-Path -LiteralPath $backup) {
    $previousHash = Get-PluginHash $backup
    if (-not $versions.ContainsKey($previousHash) -or ($current -ne $releaseHash -and $current -ne $previousHash)) {
        throw "Unexpected backup at $backup. No changes made."
    }
} elseif ($current -eq $releaseHash -and $Mode -eq 'Rollback') {
    throw 'Missing previous DLL backup. Run Rollback from the original upgrade folder.'
}
if ($Mode -eq 'Validate') {
    if ($current -eq $releaseHash) { Write-Output 'Verified installed 1.1.28.' }
    else { Write-Output "Verified installed $($versions[$current])." }
    return
}

$currentIni = if ([IO.File]::Exists($liveIni)) { Get-PluginHash $liveIni } else { '' }
if ($Mode -eq 'Install') {
    if ($current -eq $releaseHash) { Write-Output '1.1.28 is already installed.'; return }
    if (-not [IO.File]::Exists($backup)) { [IO.File]::Copy($live, $backup, $false) }
    if ((Get-PluginHash $backup) -ne $previousHash) { throw 'Previous DLL backup failed verification.' }
    if (-not (Test-Path -LiteralPath $receipt)) {
        $priorIni = ''
        if ($stockInis -contains $currentIni) {
            if (-not [IO.File]::Exists($backupIni)) { [IO.File]::Copy($liveIni, $backupIni, $false) }
            if ((Get-PluginHash $backupIni) -ne $currentIni) { throw 'Previous INI backup failed verification.' }
            $priorIni = $currentIni
        }
        $record = @{ path=$root; dll=$releaseHash; previous=$previousHash; priorIni=$priorIni } | ConvertTo-Json
        Write-NewFile $receipt ([Text.Encoding]::UTF8.GetBytes($record))
    }
    $source = $package
    $wanted = $releaseHash
} else {
    if ($current -ne $releaseHash) { Write-Output "$($versions[$current]) is already installed."; return }
    $source = $backup
    $wanted = $previousHash
}
$receiptHash = Get-PluginHash $receipt
$record = Get-Content -LiteralPath $receipt -Encoding UTF8 -Raw | ConvertFrom-Json
if ($record.path -isnot [string] -or $record.dll -isnot [string] -or $record.previous -isnot [string] -or
    $record.priorIni -isnot [string] -or ($record.priorIni -and $stockInis -notcontains $record.priorIni) -or
    $record.path -ne $root -or $record.dll -ne $releaseHash -or $record.previous -ne $previousHash) {
    throw 'Upgrade receipt mismatch. No installed files changed.'
}

# Stage both files before committing. A custom, missing or subsequently edited
# INI stays under the user's control, including during rollback.
$changes = @(@{ path=$live; source=$source; from=$current; to=$wanted })
$expectedIni = if ($Mode -eq 'Install') { $record.priorIni } else { $hotkeyIni }
if ($record.priorIni -and $currentIni -eq $expectedIni) {
    if ((Get-PluginHash $backupIni) -ne $record.priorIni) { throw 'Previous INI backup failed verification.' }
    if ($Mode -eq 'Install') {
        $changes += @{ path=$liveIni; source=$packageIni; from=$currentIni; to=$hotkeyIni }
    } else {
        $changes += @{ path=$liveIni; source=$backupIni; from=$currentIni; to=$record.priorIni }
    }
}
$applied = @()
try {
    foreach ($file in $changes) {
        $file.stage = "$($file.path).$([guid]::NewGuid()).tmp"
        $file.old = "$($file.stage).old"
        [IO.File]::Copy($file.source, $file.stage, $false)
        if ((Get-PluginHash $file.stage) -ne $file.to) { throw "Staging failed for $($file.path)" }
    }
    Assert-GameClosed
    if ((Get-PluginHash $backup) -ne $previousHash -or (Get-PluginHash $receipt) -ne $receiptHash -or
        ($changes.Count -gt 1 -and (Get-PluginHash $backupIni) -ne $record.priorIni)) {
        throw 'Backup or upgrade receipt changed during staging.'
    }
    foreach ($file in $changes) {
        if (-not [IO.File]::Exists($file.path) -or (Get-PluginHash $file.path) -ne $file.from) {
            if ($file.path -eq $liveIni) { continue }
            throw "$live changed during staging."
        }
        [IO.File]::Replace($file.stage, $file.path, $file.old)
        $applied = @($file) + $applied
        if ((Get-PluginHash $file.old) -ne $file.from -or (Get-PluginHash $file.path) -ne $file.to) {
            throw "File changed during replacement at $($file.path)"
        }
    }
} catch {
    foreach ($file in $applied) {
        try {
            if ((Get-PluginHash $file.path) -ne $file.to) { throw 'Another program edited the file.' }
            [IO.File]::Replace($file.old, $file.path, $file.stage)
        } catch {
            Write-Warning "Automatic recovery skipped for $($file.path). Prior file retained at $($file.old). $_"
        }
    }
    throw
} finally {
    foreach ($file in $changes) {
        if ([IO.File]::Exists($file.stage)) { [IO.File]::Delete($file.stage) }
    }
}
foreach ($file in $applied) { [IO.File]::Delete($file.old) }
if ($Mode -eq 'Install') {
    if ($applied.Count -eq 1) {
        Write-Output "Kept existing settings. Under [Flight] in $liveIni, ToggleModeVK=119 selects F8 and RollDriftMilliseconds=180 gives the default roll drift. Set RollDriftMilliseconds=0 to disable it."
    }
    Write-Output 'Installed 1.1.28. Launch through SFSE. Keep this folder for rollback.'
} else { Write-Output "Restored $($versions[$previousHash])." }
