param(
    [string]$Qt = "C:/Qt/6.8.3/msvc2022_64",
    [string]$Out = "dist",
    [string]$OpenCV = "C:/Users/37549/Tools/opencv-4.10.0/opencv/build/x64/vc16/bin",
    [string]$Sherpa = "C:/Users/37549/Tools/sherpa-onnx-2.0.4",
    [string]$VoiceModels = "C:/Users/37549/Tools/tender-voice-models"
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
    Copy-Item -Force "build/release/Release/Tender.exe" "$Out/Tender.exe"
    if (Test-Path "$OpenCV/opencv_world4100.dll") {
        Copy-Item -Force "$OpenCV/opencv_world4100.dll" "$Out/opencv_world4100.dll"
        if (Test-Path "$OpenCV/opencv_videoio_msmf4100_64.dll") {
            Copy-Item -Force "$OpenCV/opencv_videoio_msmf4100_64.dll" "$Out/opencv_videoio_msmf4100_64.dll"
        }
    }
    foreach ($dll in @("sherpa-onnx-c-api.dll", "onnxruntime.dll", "onnxruntime_providers_shared.dll")) {
        if (Test-Path "$Sherpa/lib/$dll") {
            Copy-Item -Force "$Sherpa/lib/$dll" "$Out/$dll"
        }
    }
    if (Test-Path "assets/cursors") {
        New-Item -ItemType Directory -Force -Path "$Out/cursors" | Out-Null
        Copy-Item -Recurse -Force "assets/cursors/*" "$Out/cursors/"
    }
    if (Test-Path "$VoiceModels/sensevoice/model.int8.onnx") {
        New-Item -ItemType Directory -Force -Path "$Out/models/voice" | Out-Null
        foreach ($sub in @("sensevoice", "punct", "vad")) {
            if (Test-Path "$VoiceModels/$sub") {
                Copy-Item -Recurse -Force "$VoiceModels/$sub" "$Out/models/voice/"
            }
        }
    }
    & "$Qt/bin/windeployqt.exe" --release --no-translations --qmldir "qml" "$Out/Tender.exe"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Write-Host "Packaged: $root/$Out/Tender.exe"
} finally {
    Pop-Location
}
