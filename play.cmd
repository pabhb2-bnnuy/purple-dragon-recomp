@echo off
rem Drag your disc image onto this file to make the game and play it.
rem After the first time, just double-click it. Options go after the image: --limit 60
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\play.ps1" %*
if errorlevel 1 pause
