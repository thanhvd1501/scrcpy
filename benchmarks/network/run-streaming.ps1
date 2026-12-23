# Launch the locally built matching pair; no install, Wi-Fi/ADB setup, or admin changes.
# With no arguments, show help rather than opening a device.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$app = Join-Path $root 'build-streaming-release\app'
$client = Join-Path $app 'scrcpy.exe'
$server = Join-Path $app 'scrcpy-server'
if (!(Test-Path -LiteralPath $client -PathType Leaf) -or !(Test-Path -LiteralPath $server -PathType Leaf)) {
    throw "Missing matched client/server in $app. See benchmarks/network/README.md."
}
$oldPath = $env:PATH
$oldServer = $env:SCRCPY_SERVER_PATH
$oldIcon = $env:SCRCPY_ICON_DIR
$oldAdb = $env:ADB
try {
    $ucrt = Join-Path $HOME 'scrcpy-benchmark-toolchain\msys64\ucrt64\bin'
    if (Test-Path -LiteralPath $ucrt -PathType Container) { $env:PATH = "$ucrt;$env:PATH" }
    if (!$env:ADB -and !(Get-Command adb.exe -ErrorAction SilentlyContinue)) {
        $knownAdb = Join-Path $HOME 'Downloads\scrcpy-win64-v5.1\scrcpy-win64-v5.1\adb.exe'
        if (Test-Path -LiteralPath $knownAdb -PathType Leaf) { $env:ADB = $knownAdb }
    }
    $env:SCRCPY_SERVER_PATH = $server
    $env:SCRCPY_ICON_DIR = Join-Path $root 'app\data'
    if ($args.Count -eq 0) { & $client --help } else { & $client @args }
    $status = $LASTEXITCODE
} finally {
    $env:PATH = $oldPath
    $env:SCRCPY_SERVER_PATH = $oldServer
    $env:SCRCPY_ICON_DIR = $oldIcon
    $env:ADB = $oldAdb
}
exit $status
