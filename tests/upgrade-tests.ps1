#Requires -Version 5.1
$ErrorActionPreference = 'Stop'
$script:checks = 0

function Set-FixtureFile($Path, $Text) { [IO.File]::WriteAllText($Path, $Text) }
function Assert-Check($Value, $Message) {
    if (-not $Value) { throw $Message }
    $script:checks++
}
function Test-Rejection($Action, $Reason) {
    $message = ''
    try { & $fixture -Mode $Action -GamePath $root | Out-Null }
    catch { $message = $_.Exception.Message }
    Assert-Check ($message -match $Reason) "Expected $Action rejection matching '$Reason'. Saw '$message'."
}
function Get-FakeProcess {
    param($Name, $ErrorAction)
    if ($busy) { return 'mock' }
    if (Get-ChildItem -LiteralPath $plugins -Filter '*.tmp') {
        if ($startDuringStage) { return 'mock' }
        if ($backupChangedDuringStage) { Set-FixtureFile $backup $other }
        if ($iniBackupChangedDuringStage) { Set-FixtureFile $iniBackup 'bad backup' }
        if ($receiptChangedDuringStage) { Set-FixtureFile $upgradeReceipt 'replaced' }
        if ($editedDuringStage) { Set-FixtureFile $settings 'user edited during update' }
        if ($changedDuringStage) { Set-FixtureFile $live 'external replacement' }
    }
}

function Test-UpgradeFrom([string]$previous, [string]$other) {
    $work = Join-Path $PSScriptRoot ("upgrade-test-" + [guid]::NewGuid())
    $root = Join-Path $work ('Test game ' + [char]0x03B1)
    $pkg = Join-Path $work 'output\Release-1.1.17'
    $plugins = Join-Path $root 'Data\SFSE\Plugins'
    $files = Join-Path $pkg 'Data\SFSE\Plugins'
    $live = Join-Path $plugins 'RealZeroGMovement.dll'
    $settings = Join-Path $plugins 'RealZeroGMovement.ini'
    $receipt = Join-Path $work 'RealZeroGMovement.install.json'
    $priorBackups = foreach ($version in 1..8) {
        Join-Path $work "output\Test$($version + 1)\RealZeroGMovement.Test$version.bak"
    }
    $priorFolder = Join-Path $work 'output\Release-1.1.0'
    $priorBackups += foreach ($file in 'RealZeroGMovement.Test9.bak','RealZeroGMovement.Test9.ini.bak','RealZeroGMovement.upgrade.json','RealZeroGMovement.install.json') {
        Join-Path $priorFolder $file
    }
    $priorBackups += foreach ($file in 'RealZeroGMovement.1.1.0.bak','RealZeroGMovement.upgrade.json','RealZeroGMovement.install.json') {
        Join-Path $work "output\Release-1.1.1\$file"
    }
    $priorBackups += foreach ($file in 'RealZeroGMovement.1.1.1.bak','RealZeroGMovement.upgrade.json','RealZeroGMovement.install.json') {
        Join-Path $work "output\Release-1.1.2\$file"
    }
    $priorBackups += foreach ($version in '1.1.3','1.1.4','1.1.5','1.1.6','1.1.7','1.1.8','1.1.9','1.1.10','1.1.11','1.1.12','1.1.13','1.1.14','1.1.15','1.1.16') {
        foreach ($file in 'RealZeroGMovement.previous.bak','RealZeroGMovement.upgrade.json','RealZeroGMovement.install.json') {
            Join-Path $work "output\Release-$version\$file"
        }
    }
    $priorBackups += Join-Path $work 'output\Release-1.1.15\RealZeroGMovement.previous.ini.bak'
    $priorBackups += Join-Path $work 'output\Release-1.1.16\RealZeroGMovement.previous.ini.bak'
    $backup = Join-Path $pkg 'RealZeroGMovement.previous.bak'
    $iniBackup = Join-Path $pkg 'RealZeroGMovement.previous.ini.bak'
    $upgradeReceipt = Join-Path $pkg 'RealZeroGMovement.upgrade.json'
    $source = Join-Path $files 'RealZeroGMovement.dll'
    $fixture = Join-Path $pkg 'upgrade.ps1'
    $script:busy = $false
    $script:startDuringStage = $false
    $script:changedDuringStage = $false
    $script:editedDuringStage = $false
    $script:backupChangedDuringStage = $false
    $script:iniBackupChangedDuringStage = $false
    $script:receiptChangedDuringStage = $false

    try {
        [void][IO.Directory]::CreateDirectory($plugins)
        [void][IO.Directory]::CreateDirectory($files)
        foreach ($prior in $priorBackups) {
            [void][IO.Directory]::CreateDirectory((Split-Path -Parent $prior))
            Set-FixtureFile $prior $prior
        }
        $exe = Join-Path $root 'Starfield.exe'
        $ini = Join-Path $files 'RealZeroGMovement.ini'
        Set-FixtureFile $exe 'game'
        $newIni = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\Data\SFSE\Plugins\RealZeroGMovement.ini'))
        Set-FixtureFile $ini $newIni
        Assert-Check ((Get-FileHash -LiteralPath $ini).Hash -eq '3453656BA7DD96162EB4AEE3E942E6FDB77101366FA098D7216E88FDB5C99805') 'Packaged INI changed'
        # Self-contained fixtures for the old defaults, preserving the shipped line endings.
        $legacy = @'
[Flight]
Enabled=1
RollDegreesPerSecond=90
RollDeadzonePercent=12
InvertRoll=0

; 0 makes left/right roll. Set to 1 to roll only while holding the modifier.
StrafeByDefault=0
; In roll-by-default mode, hold the keyboard modifier to use forward/back for up/down thrust.
VerticalThrusters=1
; Windows virtual key numbers in decimal. 164 is Left Alt, 36 is Home, 0 disables.
ModifierVK=164
LevelVK=36
; Use the mapped gamepad Sprint button to strafe. Sprint still works.
GamepadSprintModifier=1
; Also accept the mapped keyboard or mouse Sprint button for sideways movement.
KeyboardSprintModifier=1

; Third-person body follows vertical look. Set to 0 for roll alone.
PitchBody=1
EyeHeightMillimeters=1670
BodyPivotMillimeters=920

; Swap Real Zero G flight and normal zero-G movement during play.
; F8 is 119. Use a Windows virtual-key number or 0 to disable the shortcut.
ToggleModeVK=119
; 0 locks your current angle as the local horizon. 1 turns upright for native controls.
CenterOnSwitch=0
; Optional controller shortcut. Set to 1 to hold L3 then R3 together for one second.
GamepadModeToggle=0
'@
        $stock = ($legacy + "`n").Replace("`r`n","`n")
        if ($previous -notin '1.1.14','1.1.15','1.1.16') {
            $last = "BodyPivotMillimeters=920`n"
            $stock = $stock.Substring(0, $stock.IndexOf($last, [StringComparison]::Ordinal) + $last.Length)
        }
        if ($previous -eq '1.1.16') {
            $stock = $newIni.Replace(
                '; Start with normal strafing. Press for free roll. Press again to lock your angle.',
                '; Press once to lock your current angle and strafe. Press again for free roll.')
            $expectedIni = 'A29C92022ABFAC5BBA8E1A7E7C7FD10425518F27794F79B98093F874448EBDD7'
        } elseif ($previous -eq '1.1.15') {
            # The original short F8 INI predates the full key reference.
            $shortIni = @'
[Flight]
; One key switches between free roll and locking your current angle to strafe.
; Windows virtual-key number in decimal. F8 = 119, F7 = 118.
ToggleModeVK=119
'@
            $stock = ($shortIni + "`n").Replace("`r`n","`n").Replace("`n","`r`n")
            $expectedIni = 'D2314FE6CDA8BACB4142B0936AD27D65706F1029FD114A935EAEB4BC6BBBD983'
        } elseif ($previous -eq '1.1.14') {
            $stock = $stock.Replace("`n","`r`n")
            $expectedIni = 'DF05FE7721092BC77AA053B265C52E306E60C2761A9B7183C4871FC0C46A3EAE'
        } elseif ($previous -in '1.1.12','1.1.13') {
            # Use the original 1.1.12 and 1.1.13 package bytes, including Windows line endings.
            $stock = $stock.Replace("`n","`r`n")
            $expectedIni = '6598CB80A32851270EA5B2960738B36327A46E23AED3DEFC0F7E3AE348D9D7F4'
        } else {
            # Earlier versions shipped without the keyboard Sprint setting.
            $stock = $stock -replace '(?m)^; Also accept the mapped keyboard[^\n]*\nKeyboardSprintModifier=1\n', ''
            $expectedIni = '326972C5B704B96FEC513ECC4B7FF64A320BAE38BA98A4DB77C534370CCED566'
        }
        Set-FixtureFile $settings $stock
        Assert-Check ((Get-FileHash -LiteralPath $settings).Hash -eq $expectedIni) 'Stock INI changed'
        Set-FixtureFile $receipt 'Test 1 receipt'
        Set-FixtureFile $source '1.1.17'
        $checksums = @{dll=(Get-FileHash -LiteralPath $source).Hash; ini=(Get-FileHash -LiteralPath $ini).Hash}
        $manifest = Join-Path $pkg 'checksums.json'
        Set-FixtureFile $manifest ($checksums | ConvertTo-Json)
        $control = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\control.ps1'))
        $upgrade = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\upgrade.ps1'))
        $actualExe = '7E9ADB1414A8E1B325E5E1F097B9B17B78DEB7EEBEDA37A333351A43A60F9D28'
        $actualDll = @{
            '1.1.2' = '3D9E4DF59C52A20F42692B1182699C5DEED152B63C138098E44A26CCFF05EC29'
            '1.1.2.2' = 'BAE66D706381DE9E0937A335CF781E75FE9D8D73A5F45644BEEF2020CF128C0F'
            '1.1.3' = 'A9F5107562227A3463DAE91BD1751B3515932D53E5AA9E29C0AD1E8A4711DCEE'
            '1.1.4' = '76F6CA8F0A67533AAF4A34102C358DCC3F8E18A7CE395D0E4F1E0107F79A5666'
            '1.1.5' = '9A37D282CBD3D28E26B12FEDC2202695D016AF1F3A44F8C1C36B2373A4906DEE'
            '1.1.6' = '653A388829BBB384ECDDC91949F3D30E45A5E99CB0DD35521F60BE358061D8CE'
            '1.1.7' = '973392A944031797DB8B8E6E49C7FB317C903B26FD490394CDF7D1A9D4A65201'
            '1.1.8' = '5B09C26247D2853759DB5819B075B9DB8A56CFF9938F5A744C350E8ECD7620F9'
            '1.1.9' = 'EB73EA9DC993C2F1DFCA7501E4E99C5C40E11322F84D36EC90C928F42DBBC458'
            '1.1.10' = 'BB1DF3CAD13169D5CBB82BEEA904654C40EF483F9E884CD3ADD14B874BE1BD38'
            '1.1.11' = 'DD0DDAEC7E46C84A8B3AFB5A003C1E06368518BDC71632C6673BB8BE4EDF2C22'
            '1.1.11 EVA R1' = 'E41651AD7A1A1DC4C67EEB25A8767CC6E6021E94D0D1C1A7DFC07BA591D2AAC5'
            '1.1.12' = 'ECF2C4710B23F297463A7618DC6C79DEB21F716EA749D577FC21840BB3322007'
            '1.1.16' = '3410691AF5EBF7599A85C8E14968D7C5F4CEEC56ED194D3DE8975319B4D74AC7'
            '1.1.15' = '9C3D9E3D0E0C0C291CCA08298120F60EAA6E160E5DF12333CC77B6142B9914BA'
            '1.1.14' = 'B8E1BD270845BA425A1EC9EF12FF2807B9D271B72ED8A3DD06CE9393687FFEE1'
            '1.1.13' = '2BAD3BD0C415E54CA41916418193D7194FFB0D29949052A7254D7670FB19E344'
        }
        Set-FixtureFile (Join-Path $pkg 'control.ps1') ($control.Replace($actualExe, (Get-FileHash -LiteralPath $exe).Hash))
        $upgrade = $upgrade.Replace($actualExe, (Get-FileHash -LiteralPath $exe).Hash)
        foreach ($version in $actualDll.Keys) {
            Set-FixtureFile $live $version
            $upgrade = $upgrade.Replace($actualDll[$version], (Get-FileHash -LiteralPath $live).Hash)
        }
        Set-FixtureFile $live $previous
        Set-FixtureFile $fixture ($upgrade.Replace('Get-Process -Name', 'Get-FakeProcess -Name'))
        Test-Rejection Install 'sfse_loader'
        Set-FixtureFile (Join-Path $root 'sfse_loader.exe') 'loader'
        Test-Rejection Install 'versionlib'
        Set-FixtureFile (Join-Path $plugins 'versionlib-1-16-244-0.bin') 'library'
        Set-FixtureFile $exe 'wrong build'
        Test-Rejection Install 'Starfield.exe'
        Set-FixtureFile $exe 'game'
        Set-FixtureFile $source 'altered'
        Test-Rejection Install 'verification failed'
        Set-FixtureFile $source '1.1.17'
        $validation = & $fixture -Mode Validate -GamePath $root
        Assert-Check ($validation -contains "Verified installed $previous.") 'Failed to recognize previous build'
        $script:busy = $true
        Test-Rejection Install 'Close Starfield'
        $script:busy = $false
        Set-FixtureFile $live 'unknown'
        Test-Rejection Install 'Unknown installed DLL'
        Test-Rejection Rollback 'Unknown installed DLL'
        Assert-Check ([IO.File]::ReadAllText($live) -eq 'unknown') 'Unknown file overwritten'
        foreach ($prior in 'Test 1','Test 2','Test 3','Test 4','Test 5','Test 6','Test 7','Test 8','Test 9','1.1.0','1.1.1','1.1.2.1') {
            Set-FixtureFile $live $prior
            Test-Rejection Install 'Unknown installed DLL'
            Test-Rejection Rollback 'Unknown installed DLL'
            Assert-Check ([IO.File]::ReadAllText($live) -eq $prior) "Unexpected change to $prior"
        }
        Assert-Check (-not [IO.File]::Exists($backup)) 'Preflight wrote backup'
        Set-FixtureFile $live $previous
        $script:startDuringStage = $true
        Test-Rejection Install 'Close Starfield'
        $script:startDuringStage = $false
        Assert-Check ([IO.File]::ReadAllText($live) -eq $previous) 'Busy game updated'
        Assert-Check ([IO.File]::ReadAllText($settings) -ceq $stock) 'Partial update changed INI'
        $script:changedDuringStage = $true
        Test-Rejection Install 'changed during staging'
        $script:changedDuringStage = $false
        Assert-Check ([IO.File]::ReadAllText($live) -eq 'external replacement') 'Replaced changed DLL'
        Assert-Check ([IO.File]::ReadAllText($settings) -ceq $stock) 'External DLL change left partial update'
        Set-FixtureFile $live $previous
        $script:backupChangedDuringStage = $true
        Test-Rejection Install 'changed during staging'
        $script:backupChangedDuringStage = $false
        Assert-Check ([IO.File]::ReadAllText($live) -eq $previous) 'Installed after losing the original backup'
        Set-FixtureFile $backup $previous
        $script:iniBackupChangedDuringStage = $true
        Test-Rejection Install 'changed during staging'
        $script:iniBackupChangedDuringStage = $false
        Assert-Check ([IO.File]::ReadAllText($live) -eq $previous) 'Installed after losing INI backup'
        Set-FixtureFile $iniBackup $stock
        $savedReceipt = [IO.File]::ReadAllText($upgradeReceipt)
        $script:receiptChangedDuringStage = $true
        Test-Rejection Install 'changed during staging'
        $script:receiptChangedDuringStage = $false
        Assert-Check ([IO.File]::ReadAllText($live) -eq $previous) 'Installed after losing the upgrade receipt'
        Set-FixtureFile $upgradeReceipt $savedReceipt
        & $fixture -Mode Install -GamePath $root | Out-Null
        & $fixture -Mode Install -GamePath $root | Out-Null
        Assert-Check ([IO.File]::ReadAllText($live) -eq '1.1.17') '1.1.17 not installed'
        Assert-Check ([IO.File]::ReadAllText($backup) -eq $previous) 'Missing verified backup'
        $validation = & $fixture -Mode Validate -GamePath $root
        Assert-Check ($validation -contains 'Verified installed 1.1.17.') 'Failed to recognize upgraded build'
        foreach ($prior in $priorBackups) {
            Assert-Check ([IO.File]::ReadAllText($prior) -ceq $prior) "Changed earlier backup at $prior"
        }
        Assert-Check ([IO.File]::ReadAllText($settings) -ceq $newIni) 'Stock settings were not migrated'
        Assert-Check ((Get-FileHash -LiteralPath $iniBackup).Hash -eq $expectedIni) 'Incorrect stock settings backup'
        Set-FixtureFile $iniBackup 'wrong'
        Test-Rejection Rollback 'INI backup'
        Assert-Check ([IO.File]::ReadAllText($live) -eq '1.1.17') 'Rolled back without valid INI backup'
        Set-FixtureFile $iniBackup $stock
        $savedReceipt = [IO.File]::ReadAllText($upgradeReceipt)
        $originalHash = (Get-FileHash -LiteralPath $backup).Hash
        Assert-Check (($savedReceipt | ConvertFrom-Json).previous -eq $originalHash) 'Receipt recorded the wrong prior build'
        Set-FixtureFile $backup $other
        Test-Rejection Rollback 'receipt'
        Assert-Check ([IO.File]::ReadAllText($live) -eq '1.1.17') 'Rolled back to a different supported DLL'
        Set-FixtureFile $backup $previous
        $invalidReceipt = $savedReceipt | ConvertFrom-Json
        $invalidReceipt.previous = @()
        Set-FixtureFile $upgradeReceipt ($invalidReceipt | ConvertTo-Json)
        Test-Rejection Rollback 'receipt'
        Set-FixtureFile $upgradeReceipt ($savedReceipt.Replace($checksums.dll, 'wrong'))
        Test-Rejection Rollback 'receipt'
        Set-FixtureFile $upgradeReceipt ($savedReceipt.Replace((Get-FileHash -LiteralPath $backup).Hash, 'wrong'))
        Test-Rejection Rollback 'receipt'
        Set-FixtureFile $upgradeReceipt $savedReceipt
        Set-FixtureFile $backup 'wrong'
        Test-Rejection Rollback 'Unexpected backup'
        [IO.File]::Delete($backup)
        Test-Rejection Rollback 'Missing previous DLL backup'
        Assert-Check ([IO.File]::ReadAllText($live) -eq '1.1.17') 'Rollback replaced DLL without backup'
        Set-FixtureFile $backup $previous
        & $fixture -Mode Rollback -GamePath $root | Out-Null
        & $fixture -Mode Rollback -GamePath $root | Out-Null
        Assert-Check ([IO.File]::ReadAllText($settings) -ceq $stock) 'Stock INI changed on rollback'
        Assert-Check ([IO.File]::ReadAllText($upgradeReceipt) -ceq $savedReceipt) 'Upgrade receipt changed'
        Assert-Check ([IO.File]::ReadAllText($live) -eq $previous) 'Original DLL not restored'
        Set-FixtureFile $live $other
        Test-Rejection Install 'Unexpected backup'
        Assert-Check ([IO.File]::ReadAllText($live) -eq $other) 'Cross-version upgrade replaced installed DLL'
        Assert-Check ([IO.File]::ReadAllText($backup) -eq $previous) 'Cross-version upgrade replaced backup'
        Assert-Check ([IO.File]::ReadAllText($upgradeReceipt) -ceq $savedReceipt) 'Cross-version upgrade replaced receipt'
        Set-FixtureFile $live $previous
        $script:editedDuringStage = $true
        & $fixture -Mode Install -GamePath $root | Out-Null
        $script:editedDuringStage = $false
        Assert-Check ([IO.File]::ReadAllText($settings) -ceq 'user edited during update') 'Overwrote racing edit'
        Set-FixtureFile $settings 'edited after install'
        & $fixture -Mode Rollback -GamePath $root | Out-Null
        Assert-Check ([IO.File]::ReadAllText($settings) -ceq 'edited after install') 'Rollback lost later edits'

        $custom = "[Flight]`r`n; $([char]0x00E9) `nRollDegreesPerSecond=131`r`nPitchBody=0`n[Other]`r`nSpecial=7"
        foreach ($encoding in [Text.Encoding]::UTF8, [Text.Encoding]::Unicode, [Text.Encoding]::BigEndianUnicode, [Text.Encoding]::GetEncoding(28591)) {
            [IO.File]::WriteAllText($settings, $custom, $encoding)
            $originalHash = (Get-FileHash -LiteralPath $settings).Hash
            $stamp = [IO.File]::GetLastWriteTimeUtc($settings)
            foreach ($mode in 'Install','Rollback') {
                & $fixture -Mode $mode -GamePath $root | Out-Null
                Assert-Check ((Get-FileHash -LiteralPath $settings).Hash -eq $originalHash) "$mode changed settings for $encoding"
                Assert-Check ([IO.File]::GetLastWriteTimeUtc($settings) -eq $stamp) "$mode rewrote settings for $encoding"
            }
        }
        # A new upgrade folder with a pre-existing custom INI must skip migration.
        [IO.File]::Delete($iniBackup)
        [IO.File]::Delete($upgradeReceipt)
        $messages = & $fixture -Mode Install -GamePath $root
        Assert-Check ($messages -match 'ToggleModeVK=119') 'No instructions for existing custom settings'
        Assert-Check (-not [IO.File]::Exists($iniBackup)) 'Backed up custom INI for migration'
        & $fixture -Mode Rollback -GamePath $root | Out-Null
        Assert-Check ((Get-FileHash -LiteralPath $settings).Hash -eq $originalHash) 'Changed custom INI'
        [IO.File]::Delete($upgradeReceipt)
        if ($previous -in '1.1.15','1.1.16') {
            # Existing full key references and a single edited digit both stay as-is.
            foreach ($existing in $newIni, $stock.Replace('ToggleModeVK=119', 'ToggleModeVK=118'), $newIni.Replace('ToggleModeVK=119', 'ToggleModeVK=118')) {
                Set-FixtureFile $settings $existing
                $stamp = [IO.File]::GetLastWriteTimeUtc($settings)
                foreach ($mode in 'Install','Rollback') {
                    & $fixture -Mode $mode -GamePath $root | Out-Null
                    Assert-Check ([IO.File]::ReadAllText($settings) -ceq $existing) "$mode changed an existing F8 reference or custom hotkey"
                    Assert-Check ([IO.File]::GetLastWriteTimeUtc($settings) -eq $stamp) "$mode rewrote preserved INI"
                }
                [IO.File]::Delete($upgradeReceipt)
            }
        }
        [IO.File]::Delete($settings)
        & $fixture -Mode Install -GamePath $root | Out-Null
        Assert-Check (-not [IO.File]::Exists($settings)) 'Created new INI on DLL update'
        & $fixture -Mode Rollback -GamePath $root | Out-Null
        Assert-Check (-not [IO.File]::Exists($settings)) 'Created new INI on rollback'
        [IO.File]::Delete($upgradeReceipt)
        Set-FixtureFile $settings $stock
        & $fixture -Mode Install -GamePath $root | Out-Null
        [IO.File]::Delete($source)
        [IO.File]::Delete($ini)
        Test-Rejection Validate 'verification failed'
        Test-Rejection Install 'verification failed'
        [IO.File]::Delete((Join-Path $root 'sfse_loader.exe'))
        [IO.File]::Delete((Join-Path $plugins 'versionlib-1-16-244-0.bin'))
        Test-Rejection Validate 'sfse_loader'
        Test-Rejection Install 'sfse_loader'
        Set-FixtureFile $exe 'updated game'
        Test-Rejection Rollback 'Starfield.exe'
        Set-FixtureFile $exe 'game'
        [IO.File]::Delete($manifest)
        Test-Rejection Rollback 'checksums.json'
        Set-FixtureFile $manifest (@{dll='broken'; ini=$checksums.ini} | ConvertTo-Json)
        Test-Rejection Rollback 'Invalid dll checksum'
        Set-FixtureFile $manifest (@{dll=$checksums.dll} | ConvertTo-Json)
        Test-Rejection Rollback 'Invalid ini checksum'
        Set-FixtureFile $manifest (@{dll=(Get-FileHash -LiteralPath $backup).Hash; ini=$checksums.ini} | ConvertTo-Json)
        Test-Rejection Rollback 'Expected a verified 1.1.17'
        Set-FixtureFile $manifest ($checksums | ConvertTo-Json)
        $script:startDuringStage = $true
        Test-Rejection Rollback 'Close Starfield'
        $script:startDuringStage = $false
        Assert-Check ([IO.File]::ReadAllText($live) -eq '1.1.17') 'Recovery preflight changed live DLL'
        & $fixture -Mode Rollback -GamePath $root | Out-Null
        Assert-Check ([IO.File]::ReadAllText($live) -eq $previous) 'Recovery without package payload or loader failed'
        Assert-Check ([IO.File]::ReadAllText($settings) -ceq $stock) 'Changed INI'
        Assert-Check ([IO.File]::ReadAllText($receipt) -eq 'Test 1 receipt') 'Changed original receipt'
        foreach ($prior in $priorBackups) {
            Assert-Check ([IO.File]::ReadAllText($prior) -ceq $prior) "Rollback changed earlier backup at $prior"
        }
        Assert-Check (-not (Get-ChildItem -LiteralPath $plugins -Filter '*.tmp*')) 'Staging residue'
    } finally {
        if (Test-Path -LiteralPath $work) {
            $resolved = (Resolve-Path -LiteralPath $work).Path
            if ((Split-Path -Parent $resolved) -ne $PSScriptRoot -or (Split-Path -Leaf $resolved) -notmatch '^upgrade-test-[a-f0-9-]{36}$') {
                throw 'Unexpected fixture path. Skipping cleanup.'
            }
            Remove-Item -LiteralPath $resolved -Recurse -Force
        }
    }
}

Test-UpgradeFrom '1.1.2' '1.1.2.2'
Test-UpgradeFrom '1.1.2.2' '1.1.2'
Test-UpgradeFrom '1.1.3' '1.1.2.2'
Test-UpgradeFrom '1.1.4' '1.1.3'
Test-UpgradeFrom '1.1.5' '1.1.4'
Test-UpgradeFrom '1.1.6' '1.1.5'
Test-UpgradeFrom '1.1.7' '1.1.6'
Test-UpgradeFrom '1.1.8' '1.1.7'
Test-UpgradeFrom '1.1.9' '1.1.8'
Test-UpgradeFrom '1.1.10' '1.1.9'
Test-UpgradeFrom '1.1.11' '1.1.11 EVA R1'
Test-UpgradeFrom '1.1.11 EVA R1' '1.1.11'
Test-UpgradeFrom '1.1.12' '1.1.11 EVA R1'
Test-UpgradeFrom '1.1.13' '1.1.12'
Test-UpgradeFrom '1.1.14' '1.1.13'
Test-UpgradeFrom '1.1.15' '1.1.14'
Test-UpgradeFrom '1.1.16' '1.1.15'
Write-Output "$script:checks upgrade checks passed on PowerShell $($PSVersionTable.PSVersion)."
