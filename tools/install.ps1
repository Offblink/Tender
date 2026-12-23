param(
    [string]$Source = "",
    [string]$Target = "",
    [switch]$NoStart,
    [switch]$Check,
    [string[]]$AppArgs = @()
)

# Tender install/update script.
# Fixed install path: %LOCALAPPDATA%\Programs\Tender (per-user, no UAC/HKLM).
# Flow: stop Tender running from the target path -> replace files in place -> start.
# Config/data live in %APPDATA%\Tender and are never touched by this script.

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($Source)) { $Source = Join-Path $root "dist" }
if ([string]::IsNullOrWhiteSpace($Target)) {
    $Target = Join-Path $env:LOCALAPPDATA "Programs\Tender"
}
$Source = [IO.Path]::GetFullPath($Source)
$Target = [IO.Path]::GetFullPath($Target)
$sourceExe = Join-Path $Source "Tender.exe"
$targetExe = Join-Path $Target "Tender.exe"

if (-not (Test-Path -LiteralPath $sourceExe -PathType Leaf)) {
    throw "Source Tender.exe not found: $sourceExe"
}
$samePath = ($Source.TrimEnd('\') -ieq $Target.TrimEnd('\'))

function Get-TenderAtTarget {
    $list = @()
    foreach ($p in @(Get-Process -Name Tender -ErrorAction SilentlyContinue)) {
        $path = $null
        try { $path = $p.Path } catch { $path = $null }
        if ($path -and ([IO.Path]::GetFullPath($path) -ieq $targetExe)) {
            $list += $p
        }
    }
    return $list
}

if ($Check) {
    Write-Host ("Source : {0}" -f $sourceExe)
    Write-Host ("Target : {0}" -f $targetExe)
    Write-Host ("Exists : {0}" -f (Test-Path -LiteralPath $targetExe -PathType Leaf))
    Write-Host ("Same   : {0}" -f $samePath)
    if (Test-Path -LiteralPath $sourceExe -PathType Leaf) {
        Write-Host ("SourceSHA256 : {0}" -f (Get-FileHash -Algorithm SHA256 -LiteralPath $sourceExe).Hash)
    }
    if (Test-Path -LiteralPath $targetExe -PathType Leaf) {
        Write-Host ("TargetSHA256 : {0}" -f (Get-FileHash -Algorithm SHA256 -LiteralPath $targetExe).Hash)
    }
    $running = @(Get-TenderAtTarget)
    Write-Host ("TargetRunning : {0}" -f (($running | ForEach-Object { $_.Id }) -join ","))
    exit 0
}

$running = @(Get-TenderAtTarget)
foreach ($p in $running) {
    Write-Host ("Stopping Tender pid {0} ({1})" -f $p.Id, $targetExe)
    try { Stop-Process -Id $p.Id -Force -ErrorAction Stop } catch { }
}
if ($running.Count -gt 0) {
    $deadline = (Get-Date).AddSeconds(10)
    while ((Get-Date) -lt $deadline) {
        if (@(Get-TenderAtTarget).Count -eq 0) { break }
        Start-Sleep -Milliseconds 150
    }
    if (@(Get-TenderAtTarget).Count -gt 0) {
        throw "Tender at target path did not exit: $targetExe"
    }
    Start-Sleep -Milliseconds 500
}

if (-not $samePath) {
    New-Item -ItemType Directory -Force -Path $Target | Out-Null
    $lastError = $null
    for ($attempt = 0; $attempt -lt 10; $attempt++) {
        try {
            $items = Get-ChildItem -LiteralPath $Source -Force
            foreach ($item in $items) {
                Copy-Item -LiteralPath $item.FullName -Destination $Target -Recurse -Force -ErrorAction Stop
            }
            $lastError = $null
            break
        } catch {
            $lastError = $_
            Start-Sleep -Milliseconds 500
        }
    }
    if ($lastError) { throw $lastError }
}

$srcHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $sourceExe).Hash
$dstHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $targetExe).Hash
if ($srcHash -ne $dstHash) {
    throw "Installed Tender.exe hash mismatch (source $srcHash, target $dstHash)"
}
Write-Host ("Installed: {0} (SHA256 {1})" -f $targetExe, $dstHash)

# If the previous Tender instance was force-stopped, its runtime cursor layer
# may still be active. The newly installed exe can restore the Windows scheme.
if (Test-Path -LiteralPath $targetExe -PathType Leaf) {
    try {
        Start-Process -FilePath $targetExe -ArgumentList "--restore-cursors" -WorkingDirectory $Target -WindowStyle Hidden -Wait | Out-Null
    } catch { }
}

if (-not $NoStart) {
    $startArgs = @{ FilePath = $targetExe; WorkingDirectory = $Target }
    if ($AppArgs.Count -gt 0) { $startArgs.ArgumentList = $AppArgs }
    $proc = Start-Process @startArgs -PassThru
    Write-Host ("Started Tender pid {0}" -f $proc.Id)
}
