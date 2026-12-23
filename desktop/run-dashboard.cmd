@echo off
setlocal
for %%I in ("%~dp0..") do set "REPO=%%~fI"
if exist "%USERPROFILE%\scrcpy-benchmark-toolchain\msys64\ucrt64\bin\Qt6Core.dll" set "PATH=%USERPROFILE%\scrcpy-benchmark-toolchain\msys64\ucrt64\bin;%PATH%"
set "APP=%REPO%\build-ui\scrcpy-dashboard.exe"
if exist "%REPO%\build-ui-glass\scrcpy-dashboard.exe" set "APP=%REPO%\build-ui-glass\scrcpy-dashboard.exe"
if exist "%REPO%\build-ui-options\scrcpy-session.exe" if exist "%REPO%\build-ui-options\scrcpy-dashboard.exe" set "APP=%REPO%\build-ui-options\scrcpy-dashboard.exe"
if not exist "%APP%" (
  echo Missing build-ui\scrcpy-dashboard.exe. See desktop\README.md. 1>&2
  exit /b 2
)
if /I "%~1"=="demo" goto demo
if /I "%~1"=="--demo" goto demo
if /I "%~1"=="--help" goto help
if not "%~1"=="" (
  echo Usage: run-dashboard.cmd [demo ^| --help] 1>&2
  exit /b 2
)
set "SCRCPY_ICON_DIR=%REPO%\app\data"
"%APP%"
exit /b %ERRORLEVEL%
:demo
"%APP%" --demo
exit /b %ERRORLEVEL%
:help
"%APP%" --help
exit /b %ERRORLEVEL%
