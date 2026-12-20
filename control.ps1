#Requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateSet('Validate', 'Install', 'Remove')]
    [string] $Mode = 'Validate',
    [string] $GamePath = 'C:\Program Files (x86)\Steam\steamapps\common\Starfield'
)
$ErrorActionPreference = 'Stop'
$name = 'RealZeroGMovement'

function Assert-StarfieldClosed {
    if (Get-Process -Name Starfield,sfse_loader -ErrorAction SilentlyContinue) {
        throw 'Close Starfield and the SFSE loader first.'
    }
}

function Test-FileDigest($Path, $Digest) {
    return (Test-Path -LiteralPath $Path -PathType Leaf) -and
        ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -eq $Digest)
}

# Stage in the target directory, then rename without overwriting an existing file.
function Write-NewFile($Path, [byte[]] $Content, $Digest) {
    $temporary = "$Path.$([guid]::NewGuid()).tmp"
    $stream = [IO.File]::Open($temporary, 'CreateNew', 'Write', 'None')
    try {
        try { $stream.Write($Content, 0, $Content.Length) }
        finally { $stream.Dispose() }
        if ($Digest -and -not (Test-FileDigest $temporary $Digest)) {
            throw "Staged file verification failed for $Path"
        }
        [IO.File]::Move($temporary, $Path)
    } finally {
        if ([IO.File]::Exists($temporary)) { [IO.File]::Delete($temporary) }
    }
}

$root = (Get-Item -LiteralPath $GamePath).FullName
if ($root -ne [IO.Path]::GetPathRoot($root)) { $root = $root.TrimEnd('\') }
$plugins = Join-Path $root 'Data\SFSE\Plugins'
$source = Join-Path $PSScriptRoot 'Data\SFSE\Plugins'
$receipt = Join-Path $PSScriptRoot "$name.install.json"
$checks = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'checksums.json') -Raw | ConvertFrom-Json
$files = foreach ($ext in 'ini', 'dll') {
    $digest = [string] $checks.$ext
    if ($digest -notmatch '^[a-f0-9]{64}$') { throw "Invalid $ext checksum in checksums.json" }
    [pscustomobject]@{
        Type = $ext
        From = Join-Path $source "$name.$ext"
        To = Join-Path $plugins "$name.$ext"
        Hash = $digest
    }
}

if ($Mode -eq 'Remove') {
    Assert-StarfieldClosed
    if (-not (Test-Path -LiteralPath $receipt -PathType Leaf)) {
        throw 'No install receipt found. Use the original extracted package or your mod manager.'
    }
    $record = Get-Content -LiteralPath $receipt -Encoding UTF8 -Raw | ConvertFrom-Json
    if ($record.path -ne $root -or $record.dll -ne $checks.dll -or $record.ini -ne $checks.ini) {
        throw 'Install receipt does not match this package and game folder.'
    }
    # Remove the DLL first. A changed DLL blocks all removal. Preserve user settings.
    foreach ($file in $files[1,0]) {
        if (-not (Test-Path -LiteralPath $file.To)) { continue }
        if (-not (Test-FileDigest $file.To $file.Hash)) {
            if ($file.Type -eq 'dll') { throw "DLL changed. Left files in place at $plugins" }
            Write-Warning "Kept the edited settings at $($file.To)"
            continue
        }
        [IO.File]::Delete($file.To)
    }
    [IO.File]::Delete($receipt)
    Write-Output "Removed $name."
    return
}

$exeHash = '7E9ADB1414A8E1B325E5E1F097B9B17B78DEB7EEBEDA37A333351A43A60F9D28'
if (-not (Test-FileDigest (Join-Path $root 'Starfield.exe') $exeHash)) {
    throw 'Starfield.exe is missing or differs from the supported Steam 1.16.244.0 build.'
}
foreach ($dependency in 'sfse_loader.exe', 'Data\SFSE\Plugins\versionlib-1-16-244-0.bin') {
    if (-not (Test-Path -LiteralPath (Join-Path $root $dependency) -PathType Leaf)) {
        throw "Missing $dependency in $root"
    }
}
foreach ($file in $files) {
    if (-not (Test-FileDigest $file.From $file.Hash)) { throw "Package verification failed for $($file.From)" }
}
if ($Mode -eq 'Validate') {
    Write-Output 'Starfield executable and package hashes match. SFSE loader and Address Library are present.'
    return
}

Assert-StarfieldClosed
foreach ($path in @($receipt) + $files.To) {
    if (Test-Path -LiteralPath $path) { throw "Refusing to overwrite $path" }
}
$record = @{ path = $root; dll = $checks.dll; ini = $checks.ini } | ConvertTo-Json
$installed = @()
try {
    foreach ($file in $files) {
        Assert-StarfieldClosed
        Write-NewFile $file.To ([IO.File]::ReadAllBytes($file.From)) $file.Hash
        $installed += $file
    }
    Write-NewFile $receipt ([Text.Encoding]::UTF8.GetBytes($record)) $null
} catch {
    foreach ($file in $installed) {
        if (Test-FileDigest $file.To $file.Hash) { [IO.File]::Delete($file.To) }
    }
    throw
}
Write-Output "Installed $name. Launch with SFSE. Keep this package folder for removal."
