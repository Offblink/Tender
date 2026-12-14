param(
    [string]$Qt = "C:/Qt/6.8.3/msvc2022_64",
    [string]$Out = "dist"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    cmake --preset windows-msvc-release
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    cmake --build --preset windows-msvc-release --parallel 8
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    New-Item -ItemType Directory -Force -Path $Out | Out-Null
    Copy-Item -Force "build/release/Release/11To8.exe" "$Out/11To8.exe"
    & "$Qt/bin/windeployqt.exe" --release --no-translations --qmldir "qml" "$Out/11To8.exe"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Write-Host "Packaged: $root/$Out/11To8.exe"
} finally {
    Pop-Location
}
