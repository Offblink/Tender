param(
    [string]$SherpaVersion = "2.0.4",
    [string]$SherpaRoot = "C:/Users/37549/Tools/sherpa-onnx-2.0.4",
    [string]$ModelDir = "C:/Users/37549/Tools/tender-voice-models",
    [string]$Mirror = "https://gh-proxy.com/"
)

$ErrorActionPreference = "Stop"

function Get-WithMirror {
    param([string]$Url, [string]$OutFile)
    if (Test-Path $OutFile) {
        $existing = Get-Item $OutFile
        if ($existing.Length -gt 0) { return }
    }
    $dir = Split-Path -Parent $OutFile
    if ($dir) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
    $mirrored = $Mirror.TrimEnd("/") + "/" + $Url
    Write-Host "Downloading $Url"
    & curl.exe --ssl-no-revoke -L --retry 5 --retry-delay 2 -C - -o $OutFile $mirrored
    if ($LASTEXITCODE -ne 0) {
        & curl.exe --ssl-no-revoke -L --retry 5 --retry-delay 2 -C - -o $OutFile $Url
    }
    if ($LASTEXITCODE -ne 0) { throw "Download failed: $Url" }
}

New-Item -ItemType Directory -Force -Path $SherpaRoot, $ModelDir | Out-Null

$runtimeTar = Join-Path $ModelDir "downloads/sherpa-onnx-v$SherpaVersion-win-x64-shared-MD-Release-no-tts.tar.bz2"
$libTar = Join-Path $ModelDir "downloads/sherpa-onnx-v$SherpaVersion-win-x64-shared-MD-Release-no-tts-lib.tar.bz2"
$modelTar = Join-Path $ModelDir "downloads/sensevoice-int8.tar.bz2"
$punctTar = Join-Path $ModelDir "downloads/punct-ct-transformer-int8.tar.bz2"
$vadFile = Join-Path $ModelDir "vad/silero_vad.onnx"

Get-WithMirror "https://github.com/k2-fsa/sherpa-onnx/releases/download/v$SherpaVersion/sherpa-onnx-v$SherpaVersion-win-x64-shared-MD-Release-no-tts.tar.bz2" $runtimeTar
Get-WithMirror "https://github.com/k2-fsa/sherpa-onnx/releases/download/v$SherpaVersion/sherpa-onnx-v$SherpaVersion-win-x64-shared-MD-Release-no-tts-lib.tar.bz2" $libTar
Get-WithMirror "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2025-09-09.tar.bz2" $modelTar
Get-WithMirror "https://github.com/k2-fsa/sherpa-onnx/releases/download/punctuation-models/sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8.tar.bz2" $punctTar
if (-not (Test-Path $vadFile)) {
    Get-WithMirror "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/silero_vad.onnx" $vadFile
}

$tmp = Join-Path $ModelDir "_extract"
if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
New-Item -ItemType Directory -Force -Path $tmp | Out-Null
& tar.exe -xjf $runtimeTar -C $tmp
& tar.exe -xjf $libTar -C $tmp
& tar.exe -xjf $modelTar -C $tmp
& tar.exe -xjf $punctTar -C $tmp

$runtime = Get-ChildItem $tmp -Directory | Where-Object { $_.Name -like "sherpa-onnx-v*-no-tts" } | Select-Object -First 1
$lib = Get-ChildItem $tmp -Directory | Where-Object { $_.Name -like "sherpa-onnx-v*-no-tts-lib" } | Select-Object -First 1
$sense = Get-ChildItem $tmp -Directory | Where-Object { $_.Name -like "*sense-voice*" } | Select-Object -First 1
$punct = Get-ChildItem $tmp -Directory | Where-Object { $_.Name -like "*punct-ct-transformer*" } | Select-Object -First 1

New-Item -ItemType Directory -Force -Path "$SherpaRoot/include/sherpa-onnx/c-api", "$SherpaRoot/lib", "$SherpaRoot/bin", "$ModelDir/sensevoice", "$ModelDir/punct", "$ModelDir/vad" | Out-Null
Copy-Item -Force "$($runtime.FullName)/include/sherpa-onnx/c-api/*.h" "$SherpaRoot/include/sherpa-onnx/c-api/"
Copy-Item -Force "$($runtime.FullName)/lib/*.lib" "$SherpaRoot/lib/"
Copy-Item -Force "$($runtime.FullName)/lib/*.dll" "$SherpaRoot/lib/"
Copy-Item -Force "$($runtime.FullName)/bin/*.dll" "$SherpaRoot/bin/"
Copy-Item -Force "$($sense.FullName)/model.int8.onnx" "$ModelDir/sensevoice/model.int8.onnx"
Copy-Item -Force "$($sense.FullName)/tokens.txt" "$ModelDir/sensevoice/tokens.txt"
Copy-Item -Force "$($punct.FullName)/model.int8.onnx" "$ModelDir/punct/model.int8.onnx"

Remove-Item -Recurse -Force $tmp
Write-Host "Voice runtime: $SherpaRoot"
Write-Host "Voice models:  $ModelDir"
