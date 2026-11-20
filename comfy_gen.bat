@echo off
chcp 65001 >nul
title ComfyUI generator
"D:\AI Art\ComfyUI_windows_portable\python_embeded\python.exe" -X utf8 "%~dp0tools\comfy_gen.py"
pause
