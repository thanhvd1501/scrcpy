# Windows adaptation of server/build_without_gradle.sh; no installation or device access.
# Requires official Android SDK platform/build-tools and a JDK, already installed.
[CmdletBinding()]
param(
    [string]$Repo,
    [Parameter(Mandatory=$true)][string]$BuildDir,
    [string]$SdkRoot=$env:ANDROID_HOME,
    [string]$JdkRoot=$env:JAVA_HOME
)
$ErrorActionPreference='Stop'
function Invoke-Checked([string]$Exe,[string[]]$Argv) {
    & $Exe @Argv
    if ($LASTEXITCODE -ne 0) { throw "$Exe exited $LASTEXITCODE" }
}
if (!$Repo) { $Repo=Join-Path $PSScriptRoot '..\..' }
$repoPath=(Resolve-Path -LiteralPath $Repo).Path
if (!$SdkRoot) { throw 'Set ANDROID_HOME or specify -SdkRoot' }
if (!$JdkRoot) { throw 'Set JAVA_HOME or specify -JdkRoot' }
$sdk=(Resolve-Path -LiteralPath $SdkRoot).Path
$jdk=(Resolve-Path -LiteralPath $JdkRoot).Path
# Derive the version/platform/tools from both supported build recipes; fail closed on drift.
$manual=[IO.File]::ReadAllText((Join-Path $repoPath 'server\build_without_gradle.sh'))
$gradle=[IO.File]::ReadAllText((Join-Path $repoPath 'server\build.gradle'))
function Match-Pin([string]$Text,[string]$Pattern) {
    $match=[regex]::Match($Text,$Pattern)
    if (!$match.Success) { throw "Required pin missing: $Pattern" }
    return $match.Groups[1].Value
}
$version=Match-Pin $manual '(?m)^SCRCPY_VERSION_NAME=(\d+\.\d+(?:\.\d+)?)\s*$'
$gradleVersion=Match-Pin $gradle '(?m)^\s*versionName\s+"(\d+\.\d+(?:\.\d+)?)"'
$platformVersion=Match-Pin $manual 'ANDROID_PLATFORM:-(\d+(?:\.\d+)?)\}'
$toolsVersion=Match-Pin $manual 'ANDROID_BUILD_TOOLS:-(\d+\.\d+\.\d+)\}'
$gradleMajor=Match-Pin $gradle '(?m)^\s*compileSdk\s*=\s*(\d+)'
$gradleMinor=[regex]::Match($gradle,'(?m)^\s*compileSdkMinor\s*=\s*(\d+)')
$gradlePlatform=$gradleMajor
if ($gradleMinor.Success -and $gradleMinor.Groups[1].Value -ne '0') { $gradlePlatform+='.'+$gradleMinor.Groups[1].Value }
$gradleTools=Match-Pin $gradle '(?m)^\s*buildToolsVersion\s*=\s*"(\d+\.\d+\.\d+)"'
if ($version -ne $gradleVersion -or $platformVersion -ne $gradlePlatform -or $toolsVersion -ne $gradleTools) {
    throw 'Manual and Gradle build pins disagree; reconcile them before building'
}
$platform=Join-Path $sdk "platforms\android-$platformVersion"
$tools=Join-Path $sdk "build-tools\$toolsVersion"
Write-Host "Server $version, platform $platformVersion, build-tools $toolsVersion"
$jar=Join-Path $platform 'android.jar'
$aidlFramework=Join-Path $platform 'framework.aidl'
$lambda=Join-Path $tools 'core-lambda-stubs.jar'
$aidl=Join-Path $tools 'aidl.exe'
$d8=Join-Path $tools 'd8.bat'
$javac=Join-Path $jdk 'bin\javac.exe'
$jarExe=Join-Path $jdk 'bin\jar.exe'
foreach($p in $jar,$aidlFramework,$lambda,$aidl,$d8,$javac,$jarExe) {
    if (!(Test-Path -LiteralPath $p -PathType Leaf)) { throw "Missing required input: $p" }
}
# Fresh directory, no deletion or overwriting prior outputs.
if (Test-Path -LiteralPath $BuildDir) { throw "Choose an unused build dir: $BuildDir" }
$build=(New-Item -ItemType Directory -Path $BuildDir).FullName
$classes=(New-Item -ItemType Directory -Path (Join-Path $build classes)).FullName
$gen=(New-Item -ItemType Directory -Path (Join-Path $build gen)).FullName
$cfgDir=(New-Item -ItemType Directory -Path (Join-Path $gen 'com\genymobile\scrcpy') -Force).FullName
$utf8=[Text.UTF8Encoding]::new($false)
$cfg='package com.genymobile.scrcpy; public final class BuildConfig {{ public static final boolean DEBUG = false; public static final String VERSION_NAME = "{0}"; }}' -f $version
[IO.File]::WriteAllText((Join-Path $cfgDir 'BuildConfig.java'),$cfg,$utf8)
$env:JAVA_HOME=$jdk
$env:Path="$jdk\bin;$env:Path"
$aidlSources=Join-Path $repoPath 'server\src\main\aidl'
Push-Location -LiteralPath $aidlSources
try {
    Invoke-Checked $aidl @("-o$gen","-I$aidlSources",(Join-Path $aidlSources 'android\content\IOnPrimaryClipChangedListener.aidl'))
    Invoke-Checked $aidl @("-o$gen","-I$aidlSources",'-p',$aidlFramework,(Join-Path $aidlSources 'android\view\IDisplayWindowListener.aidl'))
} finally {
    Pop-Location
}
$src=Join-Path $repoPath 'server\src\main\java'
$inputs=@(Get-ChildItem -LiteralPath $src,$gen -Recurse -Filter '*.java' -File | Select-Object -ExpandProperty FullName)
if(!$inputs.Count -or !(Test-Path -LiteralPath (Join-Path $src 'com\genymobile\scrcpy\Server.java') -PathType Leaf)) { throw "Missing Java source inputs" }
# javac accepts Windows argument files with slash-separated paths and quoted spaces.
function ArgPath([string]$p) { '"' + $p.Replace('\','/') + '"' }
$lines=@('-encoding','UTF-8','-bootclasspath',(ArgPath $jar),'-cp',(ArgPath "$lambda;$gen"),'-d',(ArgPath $classes),'-source','1.8','-target','1.8')
$lines+=@($inputs|ForEach-Object { ArgPath $_ })
$argFile=Join-Path $build 'javac.args'
[IO.File]::WriteAllLines($argFile,[string[]]$lines,$utf8)
Invoke-Checked $javac @("@$argFile")
# Archive all compiled class files, including nested and generated AIDL classes.
$rawJar=Join-Path $build 'compiled-classes.jar'
Invoke-Checked $jarExe @('cf',$rawJar,'-C',$classes,'.')
$dexZip=Join-Path $build 'classes.zip'
Invoke-Checked $d8 @('--classpath',$jar,'--output',$dexZip,$rawJar)
$server=Join-Path $build 'scrcpy-server'
Copy-Item -LiteralPath $dexZip -Destination $server
$entry=@(& $jarExe tf $server)
if($LASTEXITCODE -ne 0 -or $entry -notcontains 'classes.dex') { throw 'Missing classes.dex in server archive' }
Get-FileHash -LiteralPath $server -Algorithm SHA256
"Manual server output: $server"
