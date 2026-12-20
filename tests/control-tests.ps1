#Requires -Version 5.1
$ErrorActionPreference = 'Stop'
$folder = Join-Path $PSScriptRoot ("control-test-" + [guid]::NewGuid())
$package = Join-Path $folder 'Mock Package'
$game = Join-Path $folder ('Mock Starfield ' + [char]0x03B1)
$sourcePlugins = Join-Path $package 'Data\SFSE\Plugins'
$gamePlugins = Join-Path $game 'Data\SFSE\Plugins'
$fixture = Join-Path $package 'control.ps1'
$receipt = Join-Path $package 'RealZeroGMovement.install.json'
$dll = Join-Path $gamePlugins 'RealZeroGMovement.dll'
$ini = Join-Path $gamePlugins 'RealZeroGMovement.ini'
$script:busy = $false
$script:startDuringInstall = $false
$script:checks = 0

function Assert-Result($Condition, $Reason) {
    if (-not $Condition) { throw $Reason }
    $script:checks++
}
function Test-Refusal($Action, $Pattern) {
    $message = ''
    try { & $fixture -Mode $Action -GamePath $game | Out-Null }
    catch { $message = $_.Exception.Message }
    Assert-Result ($message -match $Pattern) "Expected $Action to fail matching '$Pattern'. Got '$message'."
}
function Get-MockProcess {
    param($Name, $ErrorAction)
    if ($busy -or ($startDuringInstall -and [IO.File]::Exists($ini))) { return 'mock' }
}
function Write-MockFile($Path, $Text) { [IO.File]::WriteAllText($Path, $Text) }

try {
    [IO.Directory]::CreateDirectory($sourcePlugins) | Out-Null
    [IO.Directory]::CreateDirectory($gamePlugins) | Out-Null
    $exe = Join-Path $game 'Starfield.exe'
    $loader = Join-Path $game 'sfse_loader.exe'
    $versionLib = Join-Path $gamePlugins 'versionlib-1-16-244-0.bin'
    $sourceDll = Join-Path $sourcePlugins 'RealZeroGMovement.dll'
    $sourceIni = Join-Path $sourcePlugins 'RealZeroGMovement.ini'
    Write-MockFile $exe 'game'
    Write-MockFile $sourceDll 'test dll'
    Write-MockFile $sourceIni 'test ini'
    $digests = @{
        dll = (Get-FileHash -LiteralPath $sourceDll).Hash
        ini = (Get-FileHash -LiteralPath $sourceIni).Hash
    }
    Write-MockFile (Join-Path $package 'checksums.json') ($digests | ConvertTo-Json)
    $original = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\control.ps1'))
    $actualHash = '7E9ADB1414A8E1B325E5E1F097B9B17B78DEB7EEBEDA37A333351A43A60F9D28'
    $copy = $original.Replace($actualHash, (Get-FileHash -LiteralPath $exe).Hash)
    Write-MockFile $fixture ($copy.Replace('Get-Process -Name', 'Get-MockProcess -Name'))

    Test-Refusal Validate 'sfse_loader'
    Write-MockFile $loader 'loader'
    Test-Refusal Validate 'versionlib'
    Write-MockFile $versionLib 'version lib'
    Write-MockFile $exe 'wrong game'
    Test-Refusal Install 'Starfield.exe'
    Write-MockFile $exe 'game'
    Write-MockFile $sourceDll 'changed'
    Test-Refusal Install 'verification failed'
    Write-MockFile $sourceDll 'test dll'
    & $fixture -Mode Validate -GamePath $game | Out-Null
    Assert-Result (-not (Test-Path -LiteralPath $ini)) 'Validate installed files'

    Write-MockFile $dll 'external'
    Test-Refusal Remove 'receipt'
    Test-Refusal Install 'overwrite'
    Assert-Result ([IO.File]::ReadAllText($dll) -eq 'external') 'Replaced an unmanaged file'
    [IO.File]::Delete($dll)
    $script:busy = $true
    Test-Refusal Install 'Close Starfield'
    $script:busy = $false
    $script:startDuringInstall = $true
    Test-Refusal Install 'Close Starfield'
    $script:startDuringInstall = $false
    Assert-Result (-not (Test-Path -LiteralPath $ini)) 'Failed to roll back partial install'

    & $fixture -Mode Install -GamePath $game | Out-Null
    Assert-Result ([IO.File]::ReadAllText($dll) -eq 'test dll') 'Wrong installed DLL'
    Assert-Result ([IO.File]::ReadAllText($ini) -eq 'test ini') 'Wrong installed INI'
    Test-Refusal Install 'overwrite'
    $script:busy = $true
    Test-Refusal Remove 'Close Starfield'
    $script:busy = $false
    $recordText = [IO.File]::ReadAllText($receipt)
    Write-MockFile $receipt ($recordText.Replace($digests.ini, 'wrong hash'))
    Test-Refusal Remove 'receipt does not match'
    Write-MockFile $receipt $recordText
    Write-MockFile $dll 'other build'
    Test-Refusal Remove 'DLL changed'
    Assert-Result ([IO.File]::Exists($ini) -and [IO.File]::Exists($receipt)) 'Removal partially ran on a changed DLL'
    Write-MockFile $dll 'test dll'
    & $fixture -Mode Remove -GamePath $game | Out-Null
    Assert-Result (-not (Test-Path -LiteralPath $dll,$ini,$receipt | Where-Object { $_ })) 'Removal left files behind'
    & $fixture -Mode Install -GamePath $game | Out-Null
    Write-MockFile $ini 'edited'
    & $fixture -Mode Remove -GamePath $game -WarningAction SilentlyContinue | Out-Null
    Assert-Result ([IO.File]::ReadAllText($ini) -eq 'edited' -and -not [IO.File]::Exists($dll)) 'Failed to preserve user settings'
    $modes = (Get-Command -Name $fixture).Parameters['Mode'].Attributes |
        Where-Object { $_ -is [System.Management.Automation.ValidateSetAttribute] }
    Assert-Result (($modes.ValidValues -join ',') -eq 'Validate,Install,Remove') 'Unexpected installer mode'
    Assert-Result ([IO.File]::ReadAllText($versionLib) -eq 'version lib') 'Modified a dependency'
    Write-Output "$script:checks installer checks passed on PowerShell $($PSVersionTable.PSVersion)."
} finally {
    if (Test-Path -LiteralPath $folder) {
        $resolved = (Resolve-Path -LiteralPath $folder).Path
        if ((Split-Path -Parent $resolved) -ne $PSScriptRoot -or (Split-Path -Leaf $resolved) -notmatch '^control-test-[a-f0-9-]{36}$') {
            throw 'Unexpected mock folder. Cleanup skipped.'
        }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
