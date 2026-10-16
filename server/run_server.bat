@echo off
title Smart Speaker WebSocket Server - Milestone 4
cd /d "%~dp0"
echo ====================================================
echo Starting Smart Speaker WebSocket Test Server...
echo Host: 0.0.0.0, Port: 8765
echo ====================================================
python app.py
pause
