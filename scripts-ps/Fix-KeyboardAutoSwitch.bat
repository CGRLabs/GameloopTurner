@echo off
title Fix GameLoop Keyboard Auto-Switch
rem Double-click entry point. The .ps1 self-elevates (UAC prompt), closes
rem GameLoop, backs up, applies the fix and verifies it. Use the .ps1 from a
rem terminal instead if you need exit codes.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Fix-KeyboardAutoSwitch.ps1" -PauseAtEnd
