@echo off
rem Drag your disc image onto this file to make the game and play it.
rem After the first time, just double-click it.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\play.ps1" %1
if errorlevel 1 pause
