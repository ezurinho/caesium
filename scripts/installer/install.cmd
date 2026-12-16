@echo off
rem Caesium per-user installer payload. Runs from the extracted setup folder
rem and copies the app next to the core DLL in %LOCALAPPDATA%\Caesium.
setlocal
set "SRC=%~dp0"
if defined CAESIUM_INSTALL_DIR (
    set "DEST=%CAESIUM_INSTALL_DIR%"
) else (
    set "DEST=%LOCALAPPDATA%\Caesium"
)
if not exist "%DEST%" mkdir "%DEST%" >nul 2>nul
if not exist "%DEST%" exit /b 1

for %%F in (caesium.exe caesium-core.dll caesium-sandbox.exe caesium-signatures.json LICENSE README.md limitations.md) do (
    if not exist "%SRC%%%F" exit /b 2
    copy /Y "%SRC%%%F" "%DEST%\%%F" >nul 2>nul
    if errorlevel 1 exit /b 3
)

if not exist "%DEST%\scripts" mkdir "%DEST%\scripts" >nul 2>nul
for %%F in ("%SRC%*.lua") do (
    copy /Y "%%~fF" "%DEST%\scripts\%%~nxF" >nul 2>nul
    if errorlevel 1 exit /b 4
)

copy /Y "%SRC%uninstall.cmd" "%DEST%\uninstall.cmd" >nul 2>nul
copy /Y "%SRC%run.vbs" "%DEST%\run.vbs" >nul 2>nul

rem Version marker so the installed copy can be told apart from a zip unpack.
echo @CAESIUM_VERSION@>"%DEST%\installed.txt"
exit /b 0
