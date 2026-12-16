@echo off
rem Caesium per-user uninstaller. Removes the Start Menu shortcut, the
rem uninstall registry key and the installed files, then deletes itself.
setlocal
set "DEST=%~dp0"
if "%DEST:~-1%"=="\" set "DEST=%DEST:~0,-1%"
if defined CAESIUM_INSTALL_DIR set "DEST=%CAESIUM_INSTALL_DIR%"

set "LINK=%APPDATA%\Microsoft\Windows\Start Menu\Programs\Caesium.lnk"
if exist "%LINK%" del /F /Q "%LINK%" >nul 2>nul
reg delete "HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Caesium" /f >nul 2>nul

if exist "%DEST%\scripts" rd /s /q "%DEST%\scripts" >nul 2>nul
for %%F in (caesium.exe caesium-core.dll caesium-sandbox.exe caesium-signatures.json LICENSE README.md limitations.md installed.txt run.vbs) do (
    if exist "%DEST%\%%F" del /F /Q "%DEST%\%%F" >nul 2>nul
)
rem The folder itself can still be held by the running script; retry detached.
start "" /min cmd /c "timeout /t 1 /nobreak >nul & rd /s /q ""%DEST%"" >nul 2>nul"
rem Deleting a running batch stops the parser: jump out after the delete.
(goto) 2>nul & del "%~f0"
