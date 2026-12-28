@echo off
setlocal
for %%I in ("%~dp0..") do set "REPO=%%~fI"
set "QT_ROOT=%USERPROFILE%\scrcpy-benchmark-toolchain\msys64\ucrt64"
set "PORTABLE=%REPO%\release\local\out\scrcpy-win64-5.2-local-candidate"
if exist "%QT_ROOT%\bin\Qt6Core.dll" set "PATH=%QT_ROOT%\bin;%PATH%"
rem Fall back to the local package for adb and runtime DLLs, after the user's PATH.
if exist "%PORTABLE%\adb.exe" set "PATH=%PATH%;%PORTABLE%"
if not defined QML_IMPORT_PATH if not exist "%QT_ROOT%\share\qt6\qml\QtCore\qmldir" if exist "%PORTABLE%\qml\QtCore\qmldir" set "QML_IMPORT_PATH=%PORTABLE%\qml"
set "APP=%REPO%\build-ui\scrcpy-dashboard.exe"
if exist "%REPO%\build-ui-glass\scrcpy-dashboard.exe" set "APP=%REPO%\build-ui-glass\scrcpy-dashboard.exe"
if exist "%REPO%\build-ui-options\scrcpy-session.exe" if exist "%REPO%\build-ui-options\scrcpy-dashboard.exe" set "APP=%REPO%\build-ui-options\scrcpy-dashboard.exe"
if exist "%REPO%\build-ui-fluent\scrcpy-session.exe" if exist "%REPO%\build-ui-fluent\scrcpy-dashboard.exe" set "APP=%REPO%\build-ui-fluent\scrcpy-dashboard.exe"
if exist "%REPO%\build-ui-profiler\scrcpy-session.exe" if exist "%REPO%\build-ui-profiler\scrcpy-dashboard.exe" set "APP=%REPO%\build-ui-profiler\scrcpy-dashboard.exe"
if exist "%REPO%\build-ui-ocr\scrcpy-session.exe" if exist "%REPO%\build-ui-ocr\scrcpy-dashboard.exe" set "APP=%REPO%\build-ui-ocr\scrcpy-dashboard.exe"
if exist "%REPO%\build-ocr-multilingual-native\app\scrcpy.exe" if exist "%REPO%\build-ui-ocr-multilingual\scrcpy-session.exe" if exist "%REPO%\build-ui-ocr-multilingual\scrcpy-dashboard.exe" set "APP=%REPO%\build-ui-ocr-multilingual\scrcpy-dashboard.exe"
if not exist "%APP%" (
  echo Missing build-ui\scrcpy-dashboard.exe. See desktop\README.md. 1>&2
  if "%~1"=="" pause
  exit /b 2
)
if /I "%~1"=="demo" goto demo
if /I "%~1"=="--demo" goto demo
if /I "%~1"=="--help" goto help
if /I "%~1"=="--smoke-test" goto smoke
if not "%~1"=="" (
  echo Usage: run-dashboard.cmd [demo ^| --help ^| --smoke-test] 1>&2
  exit /b 2
)
set "SCRCPY_ICON_DIR=%REPO%\app\data"
if exist "%REPO%\build-ocr-worker\scrcpy-ocr-worker.exe" set "SCRCPY_OCR_WORKER=%REPO%\build-ocr-worker\scrcpy-ocr-worker.exe"
rem Read only installed language tags at launch (worker validates again per ROI).
set "SCRCPY_OCR_LANGUAGES="
if defined SCRCPY_OCR_WORKER for /f "delims=" %%L in ('""%SCRCPY_OCR_WORKER%" --list-languages"') do set "SCRCPY_OCR_LANGUAGES=%%L"
rem Local-only translation model/runtime. Never download/install when starting.
if not defined SCRCPY_TRANSLATE_PYTHON if exist "%LOCALAPPDATA%\Programs\Python\Python313\python.exe" set "SCRCPY_TRANSLATE_PYTHON=%LOCALAPPDATA%\Programs\Python\Python313\python.exe"
if not defined SCRCPY_TRANSLATE_SCRIPT set "SCRCPY_TRANSLATE_SCRIPT=%REPO%\app\ocr-worker\translate.py"
if not defined SCRCPY_TRANSLATE_RUNTIME if exist "%REPO%\build-ocr-translation\runtime\ctranslate2\__init__.py" set "SCRCPY_TRANSLATE_RUNTIME=%REPO%\build-ocr-translation\runtime"
if not defined SCRCPY_TRANSLATE_MODEL if exist "%REPO%\build-ocr-translation\model\model.bin" if exist "%REPO%\build-ocr-translation\model\model-provenance.json" set "SCRCPY_TRANSLATE_MODEL=%REPO%\build-ocr-translation\model"
"%APP%"
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
  echo scrcpy-dashboard exited with code %RC%. 1>&2
  pause
)
exit /b %RC%
:demo
"%APP%" --demo
exit /b %ERRORLEVEL%
:smoke
"%APP%" --demo --smoke-test
exit /b %ERRORLEVEL%
:help
"%APP%" --help
exit /b %ERRORLEVEL%
