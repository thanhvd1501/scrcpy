@echo off
setlocal
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
if not defined REPLAY_TOOLCHAIN set "REPLAY_TOOLCHAIN=%USERPROFILE%\scrcpy-benchmark-toolchain\msys64\ucrt64"
if not exist "%REPLAY_TOOLCHAIN%\bin\avcodec-*.dll" (
  echo Missing UCRT FFmpeg 9 runtime. Set REPLAY_TOOLCHAIN to its installed UCRT prefix. 1>&2
  exit /b 2
)
set "PATH=%REPLAY_TOOLCHAIN%\bin;%PATH%"
set "APP=%ROOT%\build-x07-release\scrcpy-replay-probe.exe"
if not exist "%APP%" (
  echo Missing standalone X07 prototype. Run experiments\replay\build.cmd release first. 1>&2
  exit /b 2
)
if /i "%~1"=="demo" goto demo
"%APP%" %*
exit /b %ERRORLEVEL%
:demo
if not "%~3"=="" (
  echo Usage: run.cmd demo [new_output_directory] 1>&2
  exit /b 2
)
if "%~2"=="" (
  python -B "%~dp0demo.py" --probe "%APP%"
) else (
  python -B "%~dp0demo.py" --probe "%APP%" --out-dir "%~2"
)
exit /b %ERRORLEVEL%
