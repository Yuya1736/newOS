@echo off
cd /d "%~dp0"
chcp 65001 >nul
python gui.py
if errorlevel 1 (
    echo.
    echo 如果界面没有出现，请把上面的错误和 out\gui_crash.log 发给开发者。
    pause
)
