@echo off
setlocal
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
if not defined REPLAY_TOOLCHAIN set "REPLAY_TOOLCHAIN=%USERPROFILE%\scrcpy-benchmark-toolchain\msys64\ucrt64"
if not exist "%REPLAY_TOOLCHAIN%\bin\meson.exe" (
  echo Missing Meson in UCRT toolchain. Set REPLAY_TOOLCHAIN to its installed prefix. 1>&2
  exit /b 2
)
set "PATH=%REPLAY_TOOLCHAIN%\bin;%PATH%"
set "PKG_CONFIG_PATH="
set "PKG_CONFIG_LIBDIR=%REPLAY_TOOLCHAIN%\lib\pkgconfig"
set "CC=gcc"
set "MODE=release"
if /i "%~1"=="debug" set "MODE=debug"
if /i "%~1"=="release" set "MODE=release"
if not "%~1"=="" if /i not "%~1"=="debug" if /i not "%~1"=="release" (
  echo Usage: build.cmd [debug^|release] 1>&2
  exit /b 2
)
if not "%~2"=="" (
  echo Usage: build.cmd [debug^|release] 1>&2
  exit /b 2
)
set "BUILD=%ROOT%\build-x07-%MODE%"
if not exist "%BUILD%\meson-private\coredata.dat" (
  "%REPLAY_TOOLCHAIN%\bin\meson.exe" setup "%BUILD%" "%ROOT%\experiments\replay" --buildtype=%MODE% --wrap-mode=nodownload
  if errorlevel 1 exit /b 1
)
"%REPLAY_TOOLCHAIN%\bin\meson.exe" compile -C "%BUILD%"
if errorlevel 1 exit /b %ERRORLEVEL%
"%REPLAY_TOOLCHAIN%\bin\meson.exe" test -C "%BUILD%" --print-errorlogs
exit /b %ERRORLEVEL%
