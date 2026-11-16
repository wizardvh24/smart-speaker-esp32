@echo off
title Smart Speaker WebSocket Server
cd /d "%~dp0"
echo ====================================================
echo Starting Smart Speaker WebSocket AI Server...
echo Host: 0.0.0.0, Port: 8765
echo ====================================================

if exist "%USERPROFILE%\scoop\apps\python313\current\python.exe" (
    "%USERPROFILE%\scoop\apps\python313\current\python.exe" app.py
) else (
    python app.py
)
pause
